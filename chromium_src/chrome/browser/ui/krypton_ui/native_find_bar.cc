// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/native_find_bar.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/regex_searcher.h"
#include "base/location.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "build/build_config.h"
#include "chrome/browser/enterprise/data_protection/data_protection_clipboard_utils.h"
#include "chrome/browser/ui/find_bar/find_bar_controller.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/browser_dialogs.h"
#include "chrome/browser/ui/views/find_bar_host.h"
#include "chrome/browser/ui/views/find_bar_owner.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/find_in_page/find_tab_helper.h"
#include "components/find_in_page/find_types.h"
#include "components/input/native_web_keyboard_event.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_view_host.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "krypton_ui/abi.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/rect.h"

#if BUILDFLAG(IS_WIN)
#include <windows.h>
#endif

namespace krypton_ui {
namespace {

KrRect ToRecord(const gfx::Rect& rect) {
  return {static_cast<float>(rect.x()), static_cast<float>(rect.y()),
          static_cast<float>(rect.width()), static_cast<float>(rect.height())};
}

// A regular expression that matches just `text`.
std::u16string EscapePattern(std::u16string_view text) {
  constexpr std::u16string_view kSpecial = u"\\^$.|?*+()[]{}";
  std::u16string pattern;
  pattern.reserve(text.size());
  for (const char16_t character : text) {
    if (kSpecial.contains(character)) {
      pattern.push_back(u'\\');
    }
    pattern.push_back(character);
  }
  return pattern;
}

}  // namespace

std::unique_ptr<FindBar> CreateFindBar(BrowserView& view) {
  auto* owner = FindBarOwner::From(view.browser());
  auto* adapter = view.krypton_ui();
  if (adapter && owner && NativeFindBar::Available(*adapter)) {
    return std::make_unique<NativeFindBar>(*adapter, *owner);
  }
  return std::make_unique<FindBarHost>(owner);
}

// static
void NativeFindBar::Bind(KrBrowser& host) {
  host.find_action = [](void* self, const KrFindAction* record) noexcept {
    auto& bar = static_cast<BrowserAdapter*>(self)->find_bar_;
    if (!bar || !KR_HAS_FIELD(record, KrFindAction, text)) {
      return;
    }
    Action action;
    action.kind = record->kind;
    action.value = record->value;
    action.options = record->options;
    if (record->text.size) {
      action.text = base::UTF8ToUTF16(
          std::string_view(record->text.data, record->text.size));
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&NativeFindBar::Perform, bar, std::move(action)));
  };
}

// static
bool NativeFindBar::Available(const BrowserAdapter& adapter) {
  const auto* api = adapter.session_.api();
  return api && adapter.browser_initialized_ &&
         KR_HAS_SLOT(api, KrShellUI, hide_find_bar) && api->show_find_bar &&
         api->hide_find_bar;
}

NativeFindBar::NativeFindBar(BrowserAdapter& adapter, FindBarOwner& owner)
    : adapter_(adapter.GetWeakPtr()), owner_(&owner) {
  adapter.find_bar_ = weak_factory_.GetWeakPtr();
}

NativeFindBar::~NativeFindBar() = default;

void NativeFindBar::InterfaceClosed() {
  if (browser_bar_) {
    return;
  }
  browser_bar_ = std::make_unique<FindBarHost>(owner_.get());
  browser_bar_->SetFindBarController(controller_);
  browser_bar_->SetFindTextAndSelectedRange(text_, selected_range_);
  browser_bar_->SetMatchCase(IsMatchCase());
  browser_bar_->MoveWindowIfNecessary();
  if (!std::exchange(visible_, false)) {
    return;
  }
  if (const auto* api = adapter_ ? adapter_->session_.api() : nullptr) {
    api->hide_find_bar(api->self);
  }
  browser_bar_->Show(/*animate=*/false, /*focus=*/focused_);
  if (focused_) {
    browser_bar_->SetFocusAndSelection();
  }
  // It has no way to turn the other options off.
  if (auto* tab = helper()) {
    tab->set_modes({});
    tab->StartFinding(text_, /*forward_direction=*/true, IsMatchCase(),
                      /*find_match=*/true);
  }
}

content::WebContents* NativeFindBar::contents() const {
  return controller_ ? controller_->web_contents() : nullptr;
}

find_in_page::FindTabHelper* NativeFindBar::helper() const {
  auto* page = contents();
  return page ? find_in_page::FindTabHelper::FromWebContents(page) : nullptr;
}

FindBarController* NativeFindBar::GetFindBarController() const {
  return controller_;
}

void NativeFindBar::SetFindBarController(FindBarController* controller) {
  controller_ = controller;
  if (browser_bar_) {
    browser_bar_->SetFindBarController(controller);
  }
}

void NativeFindBar::Show(bool animate, bool focus) {
  if (!browser_bar_ && (!adapter_ || !Available(*adapter_))) {
    InterfaceClosed();
  }
  if (browser_bar_) {
    if (auto* tab = helper()) {
      tab->set_modes({});
    }
    browser_bar_->Show(animate, focus);
    return;
  }
  if (!animate) {
    // Another tab with an open bar became the active one.
    if (auto* tab = helper()) {
      const auto& modes = tab->modes();
      options_ = (tab->last_search_case_sensitive() ? KR_FIND_MATCH_CASE : 0) |
                 (modes.whole_word ? KR_FIND_WHOLE_WORD : 0) |
                 (modes.regex ? KR_FIND_REGEX : 0) |
                 (modes.in_selection ? KR_FIND_IN_SELECTION : 0);
      CheckPattern();
    }
    page_had_selection_ = (options_ & KR_FIND_IN_SELECTION) != 0;
    if (focus && !focused_) {
      ++focus_serial_;
    }
  } else if (!visible_) {
    page_had_selection_ = PageHasSelection();
    result_ = find_in_page::FindNotificationDetails();
    ApplyOptions(options_ & ~KR_FIND_IN_SELECTION);
  }
  const bool opened = !std::exchange(visible_, true);
  SchedulePublish();
  if (opened) {
    owner_->OnFindBarVisibilityChanged(owner_->GetFindBarBoundingBox());
  }
}

void NativeFindBar::Hide(bool animate) {
  text_is_selection_ = false;
  if (browser_bar_) {
    browser_bar_->Hide(animate);
    return;
  }
  if (!std::exchange(visible_, false)) {
    return;
  }
  SchedulePublish();
  owner_->OnFindBarVisibilityChanged(gfx::Rect());
}

void NativeFindBar::SetFocusAndSelection() {
  if (browser_bar_) {
    browser_bar_->SetFocusAndSelection();
    return;
  }
  ++focus_serial_;
  SchedulePublish();
}

void NativeFindBar::ClearResults(
    const find_in_page::FindNotificationDetails& results) {
  if (browser_bar_) {
    browser_bar_->ClearResults(results);
    return;
  }
  result_ = find_in_page::FindNotificationDetails();
  if (!HasGlobalFindPasteboard()) {
    SetFindTextAndSelectedRange(std::u16string(), gfx::Range());
  }
}

void NativeFindBar::StopAnimation() {
  if (browser_bar_) {
    browser_bar_->StopAnimation();
  }
}

void NativeFindBar::MoveWindowIfNecessary() {
  if (browser_bar_) {
    browser_bar_->MoveWindowIfNecessary();
    return;
  }
  SchedulePublish();
}

void NativeFindBar::SetFindTextAndSelectedRange(
    const std::u16string& find_text,
    const gfx::Range& selected_range) {
  if (browser_bar_) {
    browser_bar_->SetFindTextAndSelectedRange(find_text, selected_range);
    return;
  }
  const bool from_page = std::exchange(text_is_selection_, false);
  text_ = from_page && (options_ & KR_FIND_REGEX) ? EscapePattern(find_text)
                                                  : find_text;
  selected_range_ = selected_range;
  ++text_serial_;
  CheckPattern();
  SchedulePublish();
}

std::u16string_view NativeFindBar::GetFindText() const {
  return browser_bar_ ? browser_bar_->GetFindText() : text_;
}

gfx::Range NativeFindBar::GetSelectedRange() const {
  return browser_bar_ ? browser_bar_->GetSelectedRange() : selected_range_;
}

bool NativeFindBar::IsMatchCase() const {
  return browser_bar_ ? browser_bar_->IsMatchCase()
                      : (options_ & KR_FIND_MATCH_CASE) != 0;
}

void NativeFindBar::SetMatchCase(bool match_case) {
  if (browser_bar_) {
    browser_bar_->SetMatchCase(match_case);
    return;
  }
  options_ = match_case ? options_ | KR_FIND_MATCH_CASE
                        : options_ & ~KR_FIND_MATCH_CASE;
  SchedulePublish();
}

void NativeFindBar::UpdateUIForFindResult(
    const find_in_page::FindNotificationDetails& result,
    const std::u16string& find_text) {
  if (browser_bar_) {
    browser_bar_->UpdateUIForFindResult(result, find_text);
    return;
  }
  result_ =
      find_text.empty() ? find_in_page::FindNotificationDetails() : result;
  SchedulePublish();
}

void NativeFindBar::AudibleAlert() {
  if (browser_bar_) {
    browser_bar_->AudibleAlert();
    return;
  }
#if BUILDFLAG(IS_WIN)
  // An unfinished pattern isn't a search without results.
  if (!invalid_pattern_) {
    MessageBeep(MB_OK);
  }
#endif
}

bool NativeFindBar::IsFindBarVisible() const {
  return browser_bar_ ? browser_bar_->IsFindBarVisible() : visible_;
}

void NativeFindBar::RestoreSavedFocus() {
  if (browser_bar_) {
    browser_bar_->RestoreSavedFocus();
    return;
  }
  // The interface gives the keyboard back when its bar has closed.
  if (auto* tab = helper()) {
    tab->set_find_ui_focused(false);
  }
}

bool NativeFindBar::HasGlobalFindPasteboard() const {
  return BUILDFLAG(IS_MAC);
}

void NativeFindBar::UpdateFindBarForChangedWebContents() {
  if (browser_bar_) {
    browser_bar_->UpdateFindBarForChangedWebContents();
    return;
  }
  SchedulePublish();
}

bool NativeFindBar::CanPopulateFromSelectedText() {
  auto* page = contents();
  const bool allowed =
      !page ||
      enterprise_data_protection::CanPopulateFindBarFromSelection(page);
  // The text follows right away.
  text_is_selection_ = allowed && !browser_bar_;
  return allowed;
}

const FindBarTesting* NativeFindBar::GetFindBarTesting() const {
  return browser_bar_ ? browser_bar_->GetFindBarTesting() : nullptr;
}

bool NativeFindBar::HasFocus() const {
  return browser_bar_ ? browser_bar_->HasFocus() : visible_ && focused_;
}

void NativeFindBar::CloseOverlappingBubbles() {
  owner_->CloseOverlappingBubbles();
}

views::Widget* NativeFindBar::GetHostWidget() {
  return browser_bar_ ? browser_bar_->GetHostWidget() : nullptr;
}

void NativeFindBar::Perform(const Action& action) {
  if (browser_bar_) {
    return;
  }
  if (action.kind == KR_FIND_UNAVAILABLE) {
    InterfaceClosed();
    return;
  }
  if (action.kind == KR_FIND_FOCUS) {
    focused_ = action.value != 0;
    if (auto* tab = helper(); tab && (visible_ || !focused_)) {
      tab->set_find_ui_focused(focused_);
    }
    return;
  }
  if (!visible_ || !contents()) {
    return;
  }
  switch (action.kind) {
    case KR_FIND_SEARCH:
    case KR_FIND_NEXT:
    case KR_FIND_PREVIOUS:
      Search(action);
      break;
    case KR_FIND_CLOSE:
      controller_->EndFindSession(find_in_page::SelectionAction::kKeep,
                                  find_in_page::ResultAction::kKeep);
      break;
    case KR_FIND_ACTIVATE:
      controller_->EndFindSession(find_in_page::SelectionAction::kActivate,
                                  find_in_page::ResultAction::kClear);
      break;
    case KR_FIND_SCROLL:
      Scroll(action.value);
      break;
    default:
      break;
  }
}

void NativeFindBar::Search(const Action& action) {
  auto* tab = helper();
  if (!tab) {
    return;
  }
  const bool new_text = action.text != text_;
  const bool new_options = action.options != options_;
  if (new_text) {
    text_ = action.text;
    selected_range_ = gfx::Range(text_.size());
    controller_->OnUserChangedFindText(text_);
  }
  if (new_options) {
    page_had_selection_ |= PageHasSelection();
    ApplyOptions(action.options);
  } else if (new_text) {
    CheckPattern();
  }
  const bool step = action.kind != KR_FIND_SEARCH;
  // Searching for the same again would go to the next match.
  if (!step && !new_text && !new_options) {
    return;
  }
  // Until the page answers, what's on display is about the search before this
  // one. It stays, so that the count doesn't blink with every letter.
  SchedulePublish();
  if (step && text_.empty()) {
    return;
  }
  tab->StartFinding(text_, action.kind != KR_FIND_PREVIOUS, IsMatchCase(),
                    /*find_match=*/true, /*scroll_to_match=*/true,
                    /*run_synchronously_for_testing=*/false,
                    /*skip_viewport=*/step && action.value != 0);
}

void NativeFindBar::Scroll(uint32_t destination) {
  ui::KeyboardCode key;
  int flags = ui::EF_NONE;
  switch (destination) {
    case KR_FIND_SCROLL_PAGE_UP:
      key = ui::VKEY_PRIOR;
      break;
    case KR_FIND_SCROLL_PAGE_DOWN:
      key = ui::VKEY_NEXT;
      break;
    case KR_FIND_SCROLL_START:
      key = ui::VKEY_HOME;
      flags = ui::EF_CONTROL_DOWN;
      break;
    case KR_FIND_SCROLL_END:
      key = ui::VKEY_END;
      flags = ui::EF_CONTROL_DOWN;
      break;
    default:
      return;
  }
  auto* page = contents();
  // A text field on the page would take the keys for itself.
  page->ClearFocusedElement();
  auto* widget = page->GetPrimaryMainFrame()->GetRenderViewHost()->GetWidget();
  for (const auto type :
       {ui::EventType::kKeyPressed, ui::EventType::kKeyReleased}) {
    ui::KeyEvent event(type, key, flags);
    widget->ForwardKeyboardEventWithLatencyInfo(
        input::NativeWebKeyboardEvent(event), *event.latency());
  }
}

void NativeFindBar::ApplyOptions(uint32_t options) {
  options_ = options;
  if (auto* tab = helper()) {
    const uint32_t used = options & supported();
    tab->set_modes({.whole_word = (used & KR_FIND_WHOLE_WORD) != 0,
                    .regex = (used & KR_FIND_REGEX) != 0,
                    .in_selection = (used & KR_FIND_IN_SELECTION) != 0});
  }
  CheckPattern();
}

uint32_t NativeFindBar::supported() const {
  auto* page = contents();
  const uint32_t any = KR_FIND_MATCH_CASE | KR_FIND_WHOLE_WORD | KR_FIND_REGEX;
  return page && page->GetContentsMimeType() == "application/pdf"
             ? any
             : any | KR_FIND_IN_SELECTION;
}

void NativeFindBar::CheckPattern() {
  invalid_pattern_ = (options_ & KR_FIND_REGEX) != 0 && !text_.empty() &&
                     !base::i18n::RegexPattern::Create(text_, IsMatchCase());
}

bool NativeFindBar::PageHasSelection() const {
  auto* page = contents();
  auto* view = page ? page->GetRenderWidgetHostView() : nullptr;
  return view && !view->GetSelectedText().empty();
}

void NativeFindBar::SchedulePublish() {
  if (!std::exchange(publish_pending_, true)) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&NativeFindBar::Publish, weak_factory_.GetWeakPtr()));
  }
}

void NativeFindBar::Publish() {
  publish_pending_ = false;
  if (browser_bar_ || !adapter_ || !Available(*adapter_)) {
    return;
  }
  const auto* api = adapter_->session_.api();
  if (!visible_) {
    api->hide_find_bar(api->self);
    return;
  }
  if (!contents()) {
    return;
  }
  KrFindBar bar{};
  bar.struct_size = sizeof(bar);
  const auto area = adapter_->dialogs_->PageArea(gfx::Rect());
  bar.area = ToRecord(area);
  const std::string text = base::UTF16ToUTF8(text_);
  bar.text = {text.data(), text.size()};
  bar.text_serial = text_serial_;
  bar.focus_serial = focus_serial_;
  bar.supported = supported();
  bar.options = options_ & bar.supported;
  if (text_.empty()) {
    bar.result = KR_FIND_NO_SEARCH;
  } else if (invalid_pattern_) {
    bar.result = KR_FIND_INVALID_PATTERN;
  } else if ((bar.options & KR_FIND_IN_SELECTION) && !page_had_selection_) {
    bar.result = KR_FIND_NO_SELECTION;
  } else if (result_.number_of_matches() >= 0 &&
             result_.active_match_ordinal() >= 0) {
    bar.result = KR_FIND_COUNTED;
    bar.matches = result_.number_of_matches();
    bar.active = result_.active_match_ordinal();
    auto match = result_.selection_rect();
    match.Offset(area.OffsetFromOrigin());
    match.Intersect(area);
    bar.active_match = ToRecord(match);
  }
  if (api->show_find_bar(api->self, &bar) != KR_OK) {
    InterfaceClosed();
  }
}

}  // namespace krypton_ui
