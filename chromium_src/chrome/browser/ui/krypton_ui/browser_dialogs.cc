// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/browser_dialogs.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/native_location_bar.h"
#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "content/public/browser/web_contents.h"
#include "krypton_ui/abi.h"
#include "ui/base/models/image_model.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace krypton_ui {
namespace {

bool g_keep_in_browser = false;

// Applies what the user entered to the interface's copy, so that it isn't sent
// back to where it came from.
void Remember(const DialogAction& action, DialogRecord& shown) {
  const auto field =
      std::ranges::find(shown.fields, action.field, &DialogRecord::Field::id);
  if (field == shown.fields.end()) {
    return;
  }
  switch (action.kind) {
    case KR_DIALOG_SET_CHECKED:
      field->flags = action.value ? field->flags | KR_DIALOG_FIELD_CHECKED
                                  : field->flags & ~KR_DIALOG_FIELD_CHECKED;
      break;
    case KR_DIALOG_SELECT:
      field->selected = action.value;
      break;
    case KR_DIALOG_SET_TEXT:
      field->value = action.text;
      break;
    default:
      break;
  }
}

}  // namespace

BrowserDialogs::Entry::Entry(Dialog& dialog) : dialog(&dialog) {}
BrowserDialogs::Entry::Entry(Entry&&) = default;
BrowserDialogs::Entry& BrowserDialogs::Entry::operator=(Entry&&) = default;
BrowserDialogs::Entry::~Entry() = default;

// static
void BrowserDialogs::Bind(KrBrowser& host) {
  host.dialog_action = [](void* self, const KrDialogAction* record) noexcept {
    auto& dialogs = static_cast<BrowserAdapter*>(self)->dialogs_;
    if (!dialogs || !KR_HAS_FIELD(record, KrDialogAction, text)) {
      return;
    }
    DialogAction action;
    action.field = record->field;
    action.kind = record->kind;
    action.value = record->value;
    if (record->text.size) {
      action.text.assign(record->text.data, record->text.size);
    }
    // Not through the session: its commands wait for a nested message loop to
    // end, and the answer to a dialog can be what ends it.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&BrowserDialogs::Perform,
                                  dialogs->weak_factory_.GetWeakPtr(),
                                  record->dialog, std::move(action)));
  };
  host.set_dialog_style = [](void* self, const KrDialogStyle* style) noexcept {
    auto& dialogs = static_cast<BrowserAdapter*>(self)->dialogs_;
    if (dialogs && KR_HAS_FIELD(style, KrDialogStyle, button_radius)) {
      dialogs->style_ = DialogStyle::From(*style);
    }
  };
}

// static
BrowserDialogs* BrowserDialogs::Find(const views::Widget* widget) {
  auto* browser = widget ? BrowserView::GetBrowserViewForNativeWindow(
                               widget->GetNativeWindow())
                         : nullptr;
  auto* adapter = browser ? browser->krypton_ui() : nullptr;
  return adapter ? adapter->dialogs_.get() : nullptr;
}

// static
BrowserDialogs* BrowserDialogs::For(gfx::NativeView view) {
  auto* dialogs = g_keep_in_browser
                      ? nullptr
                      : Find(views::Widget::GetWidgetForNativeView(view));
  return dialogs && dialogs->Available() ? dialogs : nullptr;
}

// static
void BrowserDialogs::ApplyStyle(gfx::NativeView view) {
  // A dialog can belong to another dialog.
  for (auto* widget = views::Widget::GetWidgetForNativeView(view); widget;
       widget = widget->parent()) {
    if (const auto* dialogs = Find(widget)) {
      if (dialogs->style_) {
        UseDialogStyle(*dialogs->style_);
      }
      return;
    }
  }
}

// static
base::AutoReset<bool> BrowserDialogs::KeepInBrowser() {
  return base::AutoReset<bool>(&g_keep_in_browser, true);
}

BrowserDialogs::BrowserDialogs(BrowserAdapter& owner) : owner_(owner) {}

BrowserDialogs::~BrowserDialogs() = default;

bool BrowserDialogs::Available() const {
  const auto* api = owner_->session_.api();
  return api && owner_->browser_initialized_ &&
         KR_HAS_SLOT(api, KrShellUI, dismiss_dialog) && api->show_dialog &&
         api->dismiss_dialog;
}

KrDialogId BrowserDialogs::Add(Dialog& dialog) {
  const KrDialogId id = ++next_id_;
  entries_.emplace(id, Entry(dialog));
  return id;
}

void BrowserDialogs::Remove(KrDialogId id) {
  const auto found = entries_.find(id);
  if (found == entries_.end()) {
    return;
  }
  const auto entry = std::move(found->second);
  entries_.erase(found);
  if (entry.shown) {
    if (const auto* api = owner_->session_.api()) {
      api->dismiss_dialog(api->self, id);
    }
  }
  ReleaseImages(entry.images);
}

bool BrowserDialogs::Show(KrDialogId id,
                          views::BubbleDialogModelHost& host,
                          const Presentation& presentation) {
  const auto found = entries_.find(id);
  const auto* api = owner_->session_.api();
  if (found == entries_.end() || !api || !CanDescribeDialog(host)) {
    return false;
  }
  std::vector<KrImageId> images;
  auto record = DescribeDialog(host, style_ && style_->dark,
                               [&](const ui::ImageModel& image) -> KrImageId {
                                 const KrImageId acquired =
                                     owner_->AcquireImage(image).value_or(0);
                                 if (acquired) {
                                   images.push_back(acquired);
                                 }
                                 return acquired;
                               });
  record.placement = presentation.placement;
  record.area = presentation.area;
  if (presentation.take_focus) {
    record.flags |= KR_DIALOG_TAKE_FOCUS;
  }
  auto& entry = found->second;
  if (entry.shown != record && ShowDialogRecord(*api, id, record) != KR_OK) {
    ReleaseImages(images);
    return false;
  }
  entry.shown = std::move(record);
  ReleaseImages(std::exchange(entry.images, std::move(images)));
  return true;
}

DialogStyle BrowserDialogs::style(bool dark) const {
  return style_.value_or(CurrentDialogStyle(dark));
}

bool BrowserDialogs::covers_window() const {
  return std::ranges::any_of(entries_, [](const auto& entry) {
    const auto& shown = entry.second.shown;
    return shown && shown->placement == KR_DIALOG_WINDOW;
  });
}

gfx::Rect BrowserDialogs::PageArea(const gfx::Rect& screen) const {
  auto* view = &*owner_->view_;
  gfx::Rect area = screen;
  if (area.IsEmpty()) {
    if (auto* contents = view->GetActiveWebContents()) {
      area = contents->GetContainerBounds();
    }
  }
  area = views::View::ConvertRectFromScreen(view, area);
  area.Intersect(view->GetLocalBounds());
  return area;
}

gfx::Rect BrowserDialogs::AnchorArea(const gfx::Rect& screen) const {
  auto* view = &*owner_->view_;
  const auto bounds = view->GetLocalBounds();
  if (!screen.IsEmpty()) {
    const auto area = views::View::ConvertRectFromScreen(view, screen);
    if (bounds.Contains(area)) {
      return area;
    }
  }
  const auto address = owner_->location_->Bounds();
  if (!address.IsEmpty() && bounds.Contains(address)) {
    return address;
  }
  auto page = PageArea(gfx::Rect());
  page.set_height(0);
  return page;
}

bool BrowserDialogs::OwnsKeyboard() const {
  return OwnsForegroundWindow(owner_->FrameWidget());
}

void BrowserDialogs::PresentWindow() {
  owner_->PresentForBrowserUI();
  auto* frame = owner_->FrameWidget();
  if (frame && frame->IsVisible() && !frame->IsMinimized() &&
      !frame->IsActive() && !OwnsKeyboard()) {
    frame->Activate();
  }
}

void BrowserDialogs::WindowActiveChanged(bool active) {
  if (std::exchange(active_, active) == active) {
    return;
  }
  const auto weak = weak_factory_.GetWeakPtr();
  std::vector<KrDialogId> ids;
  for (const auto& [id, entry] : entries_) {
    ids.push_back(id);
  }
  for (const auto id : ids) {
    if (!weak) {
      return;
    }
    if (const auto found = entries_.find(id); found != entries_.end()) {
      found->second.dialog->OnWindowActiveChanged(active);
    }
  }
}

void BrowserDialogs::InterfaceClosed() {
  const auto weak = weak_factory_.GetWeakPtr();
  while (weak && !entries_.empty()) {
    const auto id = entries_.begin()->first;
    auto& dialog = *entries_.begin()->second.dialog;
    Remove(id);
    dialog.DrawInBrowser();
  }
}

void BrowserDialogs::ReleaseImages(const std::vector<KrImageId>& images) {
  for (const auto id : images) {
    owner_->images_.Release(id);
  }
}

void BrowserDialogs::Perform(KrDialogId id, const DialogAction& action) {
  const auto found = entries_.find(id);
  if (found == entries_.end()) {
    return;
  }
  auto& dialog = *found->second.dialog;
  if (action.kind == KR_DIALOG_UNAVAILABLE) {
    Remove(id);
    dialog.DrawInBrowser();
    return;
  }
  if (found->second.shown) {
    Remember(action, *found->second.shown);
  }
  dialog.OnDialogAction(action);
}

}  // namespace krypton_ui
