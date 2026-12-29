// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

// Where the browser and the module reach a window's split pages: the window's
// adapter, and the small guarded hooks that Chromium calls.

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/numerics/safe_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/multi_page_commands.h"
#include "chrome/browser/ui/krypton_ui/multi_page_controller.h"
#include "chrome/browser/ui/krypton_ui/multi_page_protocol.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "krypton_ui/abi.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"

namespace krypton_ui {
namespace {

// `screen` as the module sees it.
KrRect InView(const views::View& view, gfx::Rect screen) {
  const auto rect = views::View::ConvertRectFromScreen(&view, screen);
  return {static_cast<float>(rect.x()), static_cast<float>(rect.y()),
          static_cast<float>(rect.width()), static_cast<float>(rect.height())};
}

MultiPageController* ControllerFor(content::WebContents* contents) {
  if (!base::FeatureList::IsEnabled(kKryptonMultiPage)) {
    return nullptr;
  }
  auto* tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  auto* browser = tab ? tab->GetBrowserWindowInterface() : nullptr;
  auto* view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  return view && view->krypton_ui() ? view->krypton_ui()->multi_page()
                                    : nullptr;
}

}  // namespace

bool BrowserAdapter::MultiPageEnabled() const {
  return multi_page_capable_;
}
bool BrowserAdapter::SnapLayoutsEnabled() const {
  const auto* api = session_.api();
  return MultiPageEnabled() && api && HasSnapLayoutProtocol(*api);
}
bool BrowserAdapter::PrepareMultiPageSelection(content::WebContents* contents) {
  if (!multi_page_) {
    return false;
  }
  if (auto* selected = contents
                           ? tabs::TabInterface::MaybeGetFromContents(contents)
                           : nullptr;
      selected && !tabs_.contains(Identity(*selected))) {
    // BrowserView can observe activation before our insertion observer. Publish
    // missing identities in model order before any group/Glance update.
    auto* model = browser_->GetTabStripModel();
    for (int index = 0; index < model->count(); ++index) {
      auto* tab = model->GetTabAtIndex(index);
      if (!tabs_.contains(Identity(*tab))) {
        Insert(*tab, base::checked_cast<size_t>(index));
      }
    }
  }
  return multi_page_->PrepareSelection(contents);
}
content::WebContents* BrowserAdapter::OpenGlance(
    NavigateParams& params,
    base::OnceCallback<void(content::NavigationHandle&)> callback,
    bool automatic) {
  if (!MultiPageEnabled()) {
    VLOG(1) << "Glance adapter rejected: multi_page_enabled=false";
    return nullptr;
  }
  if (!multi_page_) {
    multi_page_ = std::make_unique<MultiPageController>(*this);
  }
  return multi_page_->OpenGlance(params, std::move(callback), automatic);
}
bool BrowserAdapter::JoinNativeSplit(KrTabId pivot,
                                     KrTabId other,
                                     KrSplitLayout layout) {
  if (!MultiPageEnabled()) {
    return false;
  }
  // Callers can be inside a tab strip mutation, and follow the request with
  // their own activation. Join once the current task has finished.
  return session_.Defer(base::BindOnce(
      [](base::WeakPtr<BrowserAdapter> self, KrTabId pivot, KrTabId other,
         KrSplitLayout layout) {
        if (!self || !self->MultiPageEnabled()) {
          return;
        }
        if (!self->multi_page_) {
          self->multi_page_ = std::make_unique<MultiPageController>(*self);
        }
        (void)self->multi_page_->JoinSplit(pivot, other, layout);
      },
      weak_factory_.GetWeakPtr(), pivot, other, layout));
}
bool BrowserAdapter::ShowSplitChooser() {
  const auto* api = session_.api();
  return MultiPageEnabled() && api &&
         api->show_split_chooser(api->self) == KR_OK;
}

bool BrowserAdapter::ShowSplitOptions(KrTabId tab,
                                      std::optional<gfx::Rect> anchor) {
  const auto* api = session_.api();
  if (!MultiPageEnabled() || !api ||
      !KR_HAS_SLOT(api, KrShellUI, show_split_options) ||
      !api->show_split_options) {
    return false;
  }
  const auto place = InView(
      *view_,
      anchor.value_or(gfx::Rect(display::Screen::Get()->GetCursorScreenPoint(),
                                gfx::Size(1, 1))));
  return session_.Defer(base::BindOnce(
      [](base::WeakPtr<BrowserAdapter> self, KrTabId tab, KrRect anchor) {
        if (!self || !self->FindTab(tab)) {
          return;
        }
        if (const auto* api = self->session_.api();
            api && KR_HAS_SLOT(api, KrShellUI, show_split_options) &&
            api->show_split_options) {
          std::ignore = api->show_split_options(api->self, tab, anchor);
        }
      },
      weak_factory_.GetWeakPtr(), tab, place));
}

void BrowserAdapter::EditAddressOver(gfx::Rect bar) {
  const auto* api = session_.api();
  if (!api || closed_) {
    return;
  }
  if (KR_HAS_SLOT(api, KrShellUI, focus_address_at) && api->focus_address_at) {
    api->focus_address_at(api->self, true, InView(*view_, bar));
  } else {
    api->focus_address(api->self, true);
  }
}

bool BrowserAdapter::DragTabOverPage(const KrTabPageDrag& drag) {
  if (!MultiPageEnabled() || closed_ ||
      !KR_HAS_FIELD(&drag, KrTabPageDrag, y)) {
    return false;
  }
  if (!multi_page_) {
    // The controller asks the module for its metrics, which it can't answer
    // while it waits for this call. The next move finds the controller.
    if (drag.phase == KR_TAB_PAGE_DRAG_MOVE) {
      (void)session_.Defer(base::BindOnce(
          [](base::WeakPtr<BrowserAdapter> self) {
            if (self && self->MultiPageEnabled() && !self->multi_page_) {
              self->multi_page_ = std::make_unique<MultiPageController>(*self);
            }
          },
          weak_factory_.GetWeakPtr()));
    }
    return false;
  }
  auto point = gfx::ToFlooredPoint(gfx::PointF(drag.x, drag.y));
  views::View::ConvertPointToTarget(&*view_, view_->multi_contents_view(),
                                    &point);
  switch (drag.phase) {
    case KR_TAB_PAGE_DRAG_MOVE:
      return multi_page_->DragTab(drag.tab, point);
    case KR_TAB_PAGE_DRAG_DROP:
      return multi_page_->DropTab(drag.tab, point);
    default:
      multi_page_->CancelTabDrag();
      return false;
  }
}

KrResult BrowserAdapter::MultiPageCommand(const KrMultiPageCommand& command) {
  if (!MultiPageEnabled()) {
    return KR_ERR_UNSUPPORTED;
  }
  if (!KR_HAS_FIELD(&command, KrMultiPageCommand, url) ||
      (!command.url.data && command.url.size) || command.member_count > 4 ||
      (command.member_count &&
       (!command.members || command.member_size < offsetof(KrSplitMember, tab) +
                                                      sizeof(KrTabId))) ||
      (command.edit && !KR_HAS_FIELD(command.edit, KrSplitEdit, weight))) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  struct Queued {
    KrMultiPageCommand command;
    std::array<KrSplitMember, 4> members{};
    std::optional<KrSplitEdit> edit;
    std::string url;
  } queued{.command = command};
  if (command.member_count) {
    if (command.member_size >
        static_cast<size_t>(std::numeric_limits<std::ptrdiff_t>::max()) /
            command.member_count) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    const auto* bytes = reinterpret_cast<const std::byte*>(command.members);
    for (size_t i = 0; i < command.member_count; ++i) {
      size_t size = 0;
      std::memcpy(&size, bytes + i * command.member_size, sizeof(size));
      if (size < offsetof(KrSplitMember, tab) + sizeof(KrTabId) ||
          size > command.member_size) {
        return KR_ERR_INVALID_ARGUMENT;
      }
      std::memcpy(&queued.members[i], bytes + i * command.member_size,
                  std::min(size, sizeof(KrSplitMember)));
      queued.members[i].struct_size = sizeof(KrSplitMember);
    }
  }
  if (command.edit) {
    queued.edit.emplace();
    std::memcpy(&*queued.edit, command.edit,
                std::min(command.edit->struct_size, sizeof(KrSplitEdit)));
    queued.edit->struct_size = sizeof(KrSplitEdit);
  }
  queued.url.assign(command.url.data ? command.url.data : "", command.url.size);
  return session_.Defer(base::BindOnce(
             [](base::WeakPtr<BrowserAdapter> self, Queued queued) {
               if (!self || !self->MultiPageEnabled()) {
                 return;
               }
               queued.command.members = queued.members.data();
               queued.command.member_size = sizeof(KrSplitMember);
               queued.command.edit = queued.edit ? &*queued.edit : nullptr;
               queued.command.url = {queued.url.data(), queued.url.size()};
               if (!self->multi_page_) {
                 self->multi_page_ =
                     std::make_unique<MultiPageController>(*self);
               }
               (void)self->multi_page_->Command(queued.command);
             },
             weak_factory_.GetWeakPtr(), std::move(queued)))
             ? KR_OK
             : KR_ERR_PLATFORM;
}

bool AllowMultiPageSelection(tabs::TabInterface* current,
                             tabs::TabInterface* target) {
  auto* controller = current ? ControllerFor(current->GetContents()) : nullptr;
  return !controller || controller->BeforeSelection(target);
}
bool AllowMultiPageClose(content::WebContents* contents) {
  auto* controller = ControllerFor(contents);
  return !controller || controller->BeforeClose(contents);
}
bool ShouldAnimateGlanceClose(content::WebContents* contents) {
  const auto* controller = ControllerFor(contents);
  return controller && controller->ShouldAnimateGlanceClose(contents);
}
bool DeferGlanceDestruction(content::WebContents* contents) {
  auto* controller = ControllerFor(contents);
  return controller && controller->DeferGlanceDestruction(contents);
}
void MultiPageBeforeUnloadResult(content::WebContents* contents, bool proceed) {
  if (auto* controller = ControllerFor(contents)) {
    controller->BeforeUnloadResult(contents, proceed);
  }
}
void ReleaseMultiPageMemberForNativeSplit(tabs::TabInterface* tab) {
  auto* controller = tab ? ControllerFor(tab->GetContents()) : nullptr;
  if (controller) {
    (void)controller->DetachMember(
        base::checked_cast<KrTabId>(tab->GetHandle().raw_value()));
  }
}
MultiPageVisibilityChange MultiPageSelectionVisibility(
    tabs::TabInterface* current,
    tabs::TabInterface* target) {
  auto* controller = current ? ControllerFor(current->GetContents()) : nullptr;
  return controller ? controller->SelectionVisibility(target)
                    : MultiPageVisibilityChange{};
}
bool RedirectNativeSplit(tabs::TabInterface* pivot,
                         tabs::TabInterface* other,
                         bool stacked) {
  if (!pivot || !other || pivot == other ||
      !base::FeatureList::IsEnabled(kKryptonMultiPage)) {
    return false;
  }
  auto* browser = pivot->GetBrowserWindowInterface();
  if (!browser || other->GetBrowserWindowInterface() != browser) {
    return false;
  }
  // Native drops encode the requested side through tab-strip insertion order.
  // Preserve that order when creating a new Krypton pair.
  auto* model = browser->GetTabStripModel();
  if (model->GetIndexOfTab(other) < model->GetIndexOfTab(pivot)) {
    std::swap(pivot, other);
  }
  auto* view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  return view && view->krypton_ui() &&
         view->krypton_ui()->JoinNativeSplit(
             base::checked_cast<KrTabId>(pivot->GetHandle().raw_value()),
             base::checked_cast<KrTabId>(other->GetHandle().raw_value()),
             stacked ? KR_SPLIT_ROWS : KR_SPLIT_COLUMNS);
}
bool MultiPageSplitFull(tabs::TabInterface* tab) {
  const auto* controller = tab ? ControllerFor(tab->GetContents()) : nullptr;
  const auto group = controller
                         ? controller->Describe(base::checked_cast<KrTabId>(
                               tab->GetHandle().raw_value()))
                         : std::nullopt;
  return group && group->count >= 4;
}
bool ShowMultiPageSplitChooser(BrowserWindowInterface* browser) {
  if (!browser || !base::FeatureList::IsEnabled(kKryptonMultiPage)) {
    return false;
  }
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  return view && view->krypton_ui() && view->krypton_ui()->ShowSplitChooser();
}
void SetMultiPageSplitLayout(content::WebContents* source, uint32_t layout) {
  auto* tab = tabs::TabInterface::MaybeGetFromContents(source);
  auto* browser = tab ? tab->GetBrowserWindowInterface() : nullptr;
  auto* view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  auto* adapter = view ? view->krypton_ui() : nullptr;
  if (adapter && adapter->SnapLayoutsEnabled()) {
    (void)adapter->MultiPageCommand(
        {.struct_size = sizeof(KrMultiPageCommand),
         .kind = KR_MULTI_PAGE_SET_SPLIT_LAYOUT,
         .tab = base::checked_cast<KrTabId>(tab->GetHandle().raw_value()),
         .layout = static_cast<KrSplitLayout>(layout)});
  }
}
bool PinMultiPageGroup(tabs::TabInterface* tab, bool pinned) {
  auto* controller = tab ? ControllerFor(tab->GetContents()) : nullptr;
  return controller && !controller->editing_group() &&
         controller->PinGroup(
             base::checked_cast<KrTabId>(tab->GetHandle().raw_value()), pinned);
}

}  // namespace krypton_ui
