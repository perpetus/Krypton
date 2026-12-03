// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/quick_window.h"

#include <windows.h>

#include <algorithm>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/i18n/break_iterator.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/win/message_window.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_init_state.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/layout_prefs.h"
#include "chrome/browser/ui/krypton_ui/native_menus.h"
#include "chrome/browser/ui/krypton_ui/shortcut_settings.h"
#include "chrome/browser/ui/krypton_ui/sidebar_services.h"
#include "chrome/browser/ui/krypton_ui/space_profiles.h"
#include "chrome/browser/ui/krypton_ui/workspace_session.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/grit/generated_resources.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/events/event_constants.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/widget/widget.h"
#include "ui/views/win/hwnd_util.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {
constexpr char kQuickWindowAppName[] = "krypton-quick-window";
constexpr char kAddressOnlyAppName[] = "krypton-quick-window-address";
constexpr char kProfileGlyph[] = "\uE77B";
constexpr gfx::Size kQuickMinimum(400, 300);
constexpr gfx::Size kAddressOnlySize(680, 66);

KrStr Borrow(std::string_view value) {
  return {value.data(), value.size()};
}

std::string ShortSpaceName(std::string_view name) {
  auto label = base::UTF8ToUTF16(name);
  base::i18n::BreakIterator chars(label,
                                  base::i18n::BreakIterator::BREAK_CHARACTER);
  if (!chars.Init()) {
    return {};
  }
  std::vector<size_t> offsets{0};
  while (chars.Advance()) {
    offsets.push_back(chars.pos());
  }
  if (offsets.size() <= 17) {
    return std::string(name);
  }
  return base::UTF16ToUTF8(label.substr(0, offsets[8]) + u"…" +
                           label.substr(offsets[offsets.size() - 8]));
}

class QuickWindowMenu final : public ui::SimpleMenuModel,
                              public ui::SimpleMenuModel::Delegate {
 public:
  QuickWindowMenu() : ui::SimpleMenuModel(this) {}

  void AddChoice(std::u16string label,
                 std::string_view glyph,
                 bool checked,
                 base::RepeatingClosure run) {
    const int command = static_cast<int>(choices_.size()) + 1;
    choices_.push_back(std::move(run));
    AddRadioItem(command, label, 0);
    if (checked) {
      checked_ = command;
    }
    const auto text = base::UTF8ToUTF16(glyph);
    if (!text.empty()) {
      const bool symbol = text.front() >= 0xe000 && text.front() <= 0xf8ff;
      const gfx::FontList font(symbol ? "Segoe Fluent Icons, 16px"
                                      : "Segoe UI Emoji, 16px");
      gfx::Canvas canvas(gfx::Size(20, 20), 2.0f, false);
      canvas.DrawStringRectWithFlags(text, font, SK_ColorGRAY,
                                     gfx::Rect(20, 20),
                                     gfx::Canvas::TEXT_ALIGN_CENTER);
      SetIcon(GetItemCount() - 1,
              ui::ImageModel::FromImageSkia(
                  gfx::ImageSkia(gfx::ImageSkiaRep(canvas.GetBitmap(), 2.0f))));
    }
  }

 private:
  bool IsCommandIdChecked(int command) const override {
    return command == checked_;
  }
  bool IsCommandIdEnabled(int command) const override {
    return command > 0 && static_cast<size_t>(command) <= choices_.size() &&
           !choices_[command - 1].is_null();
  }
  void ExecuteCommand(int command, int) override {
    if (IsCommandIdEnabled(command)) {
      choices_[command - 1].Run();
    }
  }

  int checked_ = 0;
  std::vector<base::RepeatingClosure> choices_;
};

BrowserWindowInterface* FindMainWindow(Profile& profile) {
  BrowserWindowInterface* target = nullptr;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetType() != BrowserWindowInterface::Type::TYPE_NORMAL ||
            browser->GetProfile() != &profile || browser->IsDeleteScheduled()) {
          return true;
        }
        auto* window = browser->GetWindow();
        if (auto* view = BrowserView::GetBrowserViewForBrowser(browser);
            view && view->krypton_ui() && view->krypton_ui()->presented() &&
            view->krypton_ui()->browser_initialized() &&
            window && window->IsVisible()) {
          target = browser;
          return false;
        }
        return true;
      });
  return target;
}
class QuickWindowHotkey {
 public:
  void Update(BrowserAdapter& owner,
              Profile& profile,
              std::optional<ui::Accelerator> binding,
              bool active) {
    if (active || !owner_) {
      owner_ = owner.GetWeakPtr();
    }
    if (owner_.get() != &owner) {
      return;
    }
    profile_path_ = profile.GetPath();
    if (binding == binding_) {
      return;
    }
    Unregister();
    binding_ = binding;
    if (!binding_) {
      return;
    }
    int modifiers = MOD_NOREPEAT;
    modifiers |= binding_->IsAltDown() ? MOD_ALT : 0;
    modifiers |= binding_->IsCtrlDown() ? MOD_CONTROL : 0;
    modifiers |= binding_->IsShiftDown() ? MOD_SHIFT : 0;
    modifiers |= binding_->IsCmdDown() ? MOD_WIN : 0;
    if (!window_) {
      auto window = std::make_unique<base::win::MessageWindow>();
      if (window->Create(base::BindRepeating(&QuickWindowHotkey::OnMessage,
                                             base::Unretained(this)))) {
        window_ = std::move(window);
      }
    }
    registered_ = window_ && ::RegisterHotKey(window_->hwnd(), kId, modifiers,
                                              binding_->key_code()) != FALSE;
    if (!registered_ && !failure_logged_) {
      LOG(WARNING) << "The system-wide Quick window shortcut is unavailable.";
      failure_logged_ = true;
    }
  }

  bool Remove(const BrowserAdapter& owner) {
    if (owner_.get() != &owner) {
      return false;
    }
    Unregister();
    binding_.reset();
    owner_.reset();
    profile_path_.clear();
    window_.reset();
    return true;
  }

 private:
  void Unregister() {
    if (std::exchange(registered_, false)) {
      ::UnregisterHotKey(window_->hwnd(), kId);
    }
  }

  bool OnMessage(UINT message, WPARAM id, LPARAM, LRESULT* result) {
    if (message != WM_HOTKEY || id != kId || !registered_ || !owner_) {
      return false;
    }
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<BrowserAdapter> owner,
               const base::FilePath& path) {
              if (owner && !owner->shortcuts_suspended() &&
                  !(owner->LinkLayoutFlags() &
                    KR_LAYOUT_QUICK_WINDOW_GLOBAL_SHORTCUT_OFF)) {
                auto* manager = g_browser_process->profile_manager();
                if (auto* profile =
                        manager ? manager->GetProfileByPath(path) : nullptr) {
                  std::ignore = OpenQuickWindow(*profile, GURL());
                }
              }
            },
            owner_, profile_path_));
    *result = 0;
    return true;
  }

  static constexpr int kId = 1;
  base::WeakPtr<BrowserAdapter> owner_;
  base::FilePath profile_path_;
  std::unique_ptr<base::win::MessageWindow> window_;
  std::optional<ui::Accelerator> binding_;
  bool registered_ = false;
  bool failure_logged_ = false;
};

QuickWindowHotkey& Hotkey() {
  static base::NoDestructor<QuickWindowHotkey> hotkey;
  return *hotkey;
}
}  // namespace

bool IsQuickWindow(const BrowserWindowInterface& browser) {
  if (browser.GetType() != BrowserWindowInterface::Type::TYPE_POPUP) {
    return false;
  }
  const auto* state = BrowserInitState::From(&browser);
  return state && (state->create_params().app_name == kQuickWindowAppName ||
                   state->create_params().app_name == kAddressOnlyAppName);
}

bool IsAddressOnlyQuickWindow(const BrowserWindowInterface& browser) {
  const auto* state = BrowserInitState::From(&browser);
  return IsQuickWindow(browser) && state &&
         state->create_params().app_name == kAddressOnlyAppName;
}

gfx::Rect QuickWindowBounds(Profile& profile, bool address_only) {
  auto* screen = display::Screen::Get();
  const gfx::Point cursor =
      screen ? screen->GetCursorScreenPoint() : gfx::Point();
  auto* active = address_only ? FindMainWindow(profile) : nullptr;
  auto* window = active ? active->GetWindow() : nullptr;
  const auto native_window = window ? window->GetNativeWindow() : nullptr;
  auto monitor = screen ? screen->GetDisplayNearestPoint(cursor)
                        : display::Display();
  if (screen && native_window) {
    monitor = screen->GetDisplayNearestWindow(native_window);
  }
  auto area = monitor.work_area();
  if (area.IsEmpty() && screen) {
    area = screen->GetPrimaryDisplay().work_area();
  }
  const auto& prefs = *profile.GetPrefs();
  gfx::Size size =
      address_only
          ? kAddressOnlySize
          : gfx::Size(std::max(kQuickMinimum.width(),
                               prefs.GetInteger(kQuickWindowWidthPref)),
                      std::max(kQuickMinimum.height(),
                               prefs.GetInteger(kQuickWindowHeightPref)));
  if (area.IsEmpty()) {
    return gfx::Rect(size);
  }
  size.SetToMin(area.size());
  gfx::Rect bounds(cursor.x() - size.width() / 2,
                   cursor.y() - size.height() / 2, size.width(), size.height());
  if (address_only || !area.Contains(cursor)) {
    bounds = area;
    bounds.ClampToCenteredSize(size);
  }
  bounds.AdjustToFit(area);
  return bounds;
}

gfx::Size QuickWindowMinimumSize(const BrowserWindowInterface& browser) {
  auto* window = browser.GetWindow();
  auto* view = window ? window->GetNativeWindow() : nullptr;
  auto* screen = display::Screen::Get();
  const auto work = screen ? (view ? screen->GetDisplayNearestWindow(view)
                                   : screen->GetPrimaryDisplay())
                                 .work_area()
                           : gfx::Rect();
  const auto* browser_view = BrowserView::GetBrowserViewForBrowser(&browser);
  const auto* adapter = browser_view ? browser_view->krypton_ui() : nullptr;
  const bool address_only = adapter && adapter->browser_initialized()
                                ? adapter->IsQuickWindowAddressOnly()
                                : IsAddressOnlyQuickWindow(browser);
  auto size = address_only
                  ? gfx::Size(kQuickMinimum.width(), kAddressOnlySize.height())
                  : kQuickMinimum;
  if (!work.IsEmpty()) {
    size.SetToMin(work.size());
  }
  return size;
}

void RememberQuickWindowSize(BrowserWindowInterface& browser,
                             const gfx::Size& size) {
  auto* window = browser.GetWindow();
  const auto* view = BrowserView::GetBrowserViewForBrowser(&browser);
  if (!window || !view || !view->krypton_ui() ||
      !view->krypton_ui()->browser_initialized() || browser.IsDeleteScheduled() ||
      view->krypton_ui()->IsQuickWindowAddressOnly() || window->IsMinimized() ||
      window->IsMaximized() || window->IsFullscreen() || size.IsEmpty()) {
    return;
  }
  auto& prefs = *browser.GetProfile()->GetPrefs();
  prefs.SetInteger(kQuickWindowWidthPref, size.width());
  prefs.SetInteger(kQuickWindowHeightPref, size.height());
}

std::u16string QuickWindowTitle(const BrowserWindowInterface& browser) {
  const auto suffix =
      l10n_util::GetStringUTF16(IDS_KRYPTON_SHORTCUT_QUICK_WINDOW);
  auto* contents = browser.GetTabStripModel()->GetActiveWebContents();
  return contents && !contents->GetTitle().empty()
             ? contents->GetTitle() + u" — " + suffix
             : suffix;
}

bool OpensExternalLinksInQuickWindow(Profile& profile) {
  return profile.IsRegularProfile() &&
         !(ReadLayoutPrefs(*profile.GetPrefs()).flags &
           KR_LAYOUT_EXTERNAL_LINKS_IN_MAIN);
}

namespace {

BrowserWindowInterface* CreateQuickWindow(Profile& profile, bool address_only) {
  if (!profile.IsRegularProfile()) {
    return nullptr;
  }
  BrowserWindowCreateParams params(BrowserWindowInterface::Type::TYPE_POPUP,
                                   profile, /*from_user_gesture=*/true);
  params.app_name = address_only ? kAddressOnlyAppName : kQuickWindowAppName;
  params.omit_from_session_restore = true;
  params.should_trigger_session_restore = false;
  params.initial_bounds = QuickWindowBounds(profile, address_only);
  params.initial_origin_specified =
      BrowserWindowCreateParams::ValueSpecified::kSpecified;
  return CreateBrowserWindow(std::move(params));
}

}  // namespace

bool OpenQuickWindow(Profile& profile, const GURL& url) {
  if (!url.is_empty() && !url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }
  auto* browser = CreateQuickWindow(profile, url.is_empty());
  if (!browser) {
    return false;
  }
  const auto live_browser = browser->GetWeakPtr();
  chrome::AddTabAt(browser, url.is_empty() ? GURL("about:blank") : url,
                   /*index=*/0, /*foreground=*/true);
  auto* window = live_browser && !live_browser->IsDeleteScheduled()
                     ? live_browser->GetWindow()
                     : nullptr;
  if (!window) {
    return false;
  }
  window->Show();
  if (url.is_empty() && live_browser && !live_browser->IsDeleteScheduled()) {
    chrome::ExecuteCommand(live_browser.get(), IDC_FOCUS_LOCATION);
  }
  return true;
}

content::WebContents* OpenQuickWindowForLink(
    Profile& profile,
    content::WebContents& source,
    const content::OpenURLParams& link,
    base::OnceCallback<void(content::NavigationHandle&)>& callback) {
  if (source.GetBrowserContext() != &profile || !link.user_gesture ||
      !link.url.SchemeIsHTTPOrHTTPS()) {
    return nullptr;
  }
  auto* window = CreateQuickWindow(profile, /*address_only=*/false);
  if (!window) {
    return nullptr;
  }
  const auto live_window = window->GetWeakPtr();

  // Establish the window's own tab before navigating it with the verified
  // request. All origin, referrer and initiator metadata come from the link.
  chrome::AddTabAt(window, GURL("about:blank"), 0, /*foreground=*/true);
  if (!live_window || live_window->IsDeleteScheduled()) {
    return nullptr;
  }
  auto* contents = window->GetTabStripModel()->GetActiveWebContents();
  if (!contents) {
    if (auto* native_window = window->GetWindow()) {
      native_window->Close();
    }
    return nullptr;
  }
  const auto live_contents = contents->GetWeakPtr();
  NavigateParams params(window, link.url, link.transition);
  params.FillNavigateParamsFromOpenURLParams(link);
  params.disposition = WindowOpenDisposition::kCurrentTab;
  params.source_contents = contents;
  params.should_replace_current_entry = true;
  const auto handle = Navigate(&params);
  if (live_contents && live_window && !live_window->IsDeleteScheduled()) {
    if (auto* native_window = live_window->GetWindow()) {
      native_window->Show();
    }
  }
  if (handle && callback) {
    std::move(callback).Run(*handle);
  }
  return live_contents.get();
}

void BrowserAdapter::PromoteQuickWindow() {
  PromoteQuickWindowToSpace(0);
}

void BrowserAdapter::PublishQuickWindowInfo() {
  const auto* api = session_.api();
  if (closed_ || !KR_HAS_SLOT(api, KrShellUI, set_quick_window_info) ||
      !api->set_quick_window_info) {
    return;
  }

  auto& profile = *browser_->GetProfile();
  const auto* destination = FindMainWindow(profile);
  const auto* target =
      destination
          ? BrowserView::GetBrowserViewForBrowser(destination)->krypton_ui()
          : nullptr;
  const auto& catalog = target ? target->workspaces_ : workspaces_;
  const auto space = target ? target->active_space_ : kDefaultWorkspace;
  const auto accent = view_->GetColorProvider()->GetColor(ui::kColorAccent);
  std::vector<KrSpace> spaces;
  std::string short_name;
  for (const auto& value : catalog.spaces) {
    spaces.push_back({sizeof(KrSpace), value.id, Borrow(value.name),
                      Borrow(value.glyph), value.color ? value.color : accent});
    if (value.id == space) {
      short_name = ShortSpaceName(value.name);
    }
  }
  api->set_spaces(api->self, spaces.data(), spaces.size(), sizeof(KrSpace),
                  space);

  const auto promote = base::UTF16ToUTF8(
      ui::Accelerator(ui::VKEY_O, ui::EF_CONTROL_DOWN).GetShortcutText());
  ui::Accelerator accelerator;
  const auto close =
      view_->GetAcceleratorForCommandId(IDC_CLOSE_TAB, &accelerator)
          ? base::UTF16ToUTF8(accelerator.GetShortcutText())
          : std::string();
  std::string profile_name;
  const auto profiles = ListSpaceProfiles(profile);
  if (profiles.size() > 1) {
    for (const auto& choice : profiles) {
      if (choice.owner) {
        profile_name = base::UTF16ToUTF8(choice.name);
        break;
      }
    }
  }
  const KrQuickWindowInfo info{
      sizeof(KrQuickWindowInfo),
      space,
      Borrow(short_name),
      Borrow(promote),
      Borrow(close),
      !profile.GetPrefs()->GetBoolean(kQuickWindowIntroDismissedPref),
      Borrow(profile_name),
      Borrow(profile_name.empty() ? "" : kProfileGlyph),
      quick_window_address_only_};
  api->set_quick_window_info(api->self, &info);
}

void BrowserAdapter::RefreshQuickWindowsForProfile() {
  if (hosted_ || IsQuickWindow(*browser_)) {
    return;
  }
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [this](BrowserWindowInterface* candidate) {
        if (candidate->GetProfile() == browser_->GetProfile() &&
            IsQuickWindow(*candidate) && !candidate->IsDeleteScheduled()) {
          if (auto* view = BrowserView::GetBrowserViewForBrowser(candidate);
              view && view->krypton_ui()) {
            view->krypton_ui()->PublishQuickWindowInfo();
          }
        }
        return true;
      });
}

void BrowserAdapter::DismissQuickWindowNotice(KrDownloadId id) {
  if (!IsQuickWindow(*browser_) || closed_) {
    return;
  }
  if (id) {
    if (sidebar_) {
      sidebar_->DismissQuickWindowDownload(id);
    }
  } else {
    WindowPrefs().SetBoolean(kQuickWindowIntroDismissedPref, true);
  }
}

void BrowserAdapter::UpdateQuickWindowShortcut(std::optional<bool> active) {
  auto& profile = *browser_->GetProfile();
  if (closed_ || hosted_ || !browser_initialized_ ||
      !view_->GetWidget() || !profile.IsRegularProfile() ||
      (browser_->GetType() != BrowserWindowInterface::Type::TYPE_NORMAL &&
       !IsQuickWindow(*browser_))) {
    return;
  }
  if (!active.has_value()) {
    const auto* window = GetLiveWindow();
    if (!window) {
      return;
    }
    active = window->IsActive();
  }
  ui::Accelerator accelerator;
  const bool enabled =
      !shortcuts_suspended_ &&
      !(ReadLayoutPrefs(WindowPrefs()).flags &
        KR_LAYOUT_QUICK_WINDOW_GLOBAL_SHORTCUT_OFF) &&
      view_->GetAcceleratorForCommandId(kShortcutQuickWindow, &accelerator);
  Hotkey().Update(*this, profile,
                  enabled ? std::make_optional(accelerator) : std::nullopt,
                  *active);
}

void BrowserAdapter::ReleaseQuickWindowShortcut() {
  if (!Hotkey().Remove(*this)) {
    return;
  }
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [this](BrowserWindowInterface* candidate) {
        auto* view = BrowserView::GetBrowserViewForBrowser(candidate);
        if (view && view->krypton_ui() && view->krypton_ui() != this &&
            candidate->GetProfile()->IsRegularProfile() &&
            candidate->GetType() == BrowserWindowInterface::Type::TYPE_NORMAL &&
            !candidate->IsDeleteScheduled() &&
            view->krypton_ui()->presented() && !view->krypton_ui()->closed_) {
          view->krypton_ui()->UpdateQuickWindowShortcut();
          return false;
        }
        return true;
      });
}

void BrowserAdapter::UpdateQuickWindowActivation(bool active) {
  if (!quick_window_address_only_ || quick_window_navigating_) {
    return;
  }
  if (active) {
    if (!std::exchange(quick_window_activated_, true)) {
      ++quick_window_activation_generation_;
    }
  } else if (std::exchange(quick_window_activated_, false)) {
    std::ignore = session_.Defer(base::BindOnce(
        [](base::WeakPtr<BrowserAdapter> self, uint64_t generation) {
          if (!self || self->closed_ || !self->quick_window_address_only_ ||
              self->quick_window_navigating_ ||
              self->quick_window_activation_generation_ != generation) {
            return;
          }
          auto* browser_window = self->GetLiveWindow();
          if (!browser_window || browser_window->IsActive()) {
            return;
          }
          const auto window = views::HWNDForView(&*self->view_);
          const auto foreground = ::GetForegroundWindow();
          if (!foreground || !window ||
              ::GetAncestor(foreground, GA_ROOTOWNER) !=
                  ::GetAncestor(window, GA_ROOTOWNER)) {
            browser_window->Close();
          } else {
            self->quick_window_activated_ = true;
          }
        },
        weak_factory_.GetWeakPtr(), ++quick_window_activation_generation_));
  }
}

bool BrowserAdapter::CloseAddressOnlyQuickWindow() {
  if (closed_ || !quick_window_address_only_ || quick_window_navigating_ ||
      !GetLiveWindow()) {
    return false;
  }
  return session_.Defer(base::BindOnce(
      [](base::WeakPtr<BrowserAdapter> self, uint64_t generation) {
        if (!self || self->closed_ || !self->quick_window_address_only_ ||
            self->quick_window_navigating_ ||
            self->quick_window_activation_generation_ != generation) {
          return;
        }
        if (auto* window = self->GetLiveWindow()) {
          window->Close();
        }
      },
      weak_factory_.GetWeakPtr(), ++quick_window_activation_generation_));
}

bool BrowserAdapter::HandleQuickWindowPageKey(
    const ui::Accelerator& accelerator) {
  if (!IsQuickWindow(*browser_) || closed_ || shortcuts_suspended_ ||
      accelerator.IsRepeat() || menus_->HasOpenMenu()) {
    return false;
  }
  constexpr int kModifiers = ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN |
                             ui::EF_SHIFT_DOWN | ui::EF_COMMAND_DOWN |
                             ui::EF_ALTGR_DOWN;
  const int mods = accelerator.modifiers() & kModifiers;
  if (accelerator.key_code() == ui::VKEY_ESCAPE && !mods) {
    return CloseAddressOnlyQuickWindow();
  }
  return accelerator.key_code() == ui::VKEY_O && mods == ui::EF_CONTROL_DOWN &&
         session_.Defer(base::BindOnce(&BrowserAdapter::PromoteQuickWindow,
                                       weak_factory_.GetWeakPtr()));
}

void BrowserAdapter::OnQuickWindowNavigationStarted() {
  if (!quick_window_address_only_ ||
      std::exchange(quick_window_navigating_, true)) {
    return;
  }
  std::ignore = session_.Defer(base::BindOnce(
      &BrowserAdapter::ExpandQuickWindow, weak_factory_.GetWeakPtr()));
}

void BrowserAdapter::ExpandQuickWindow() {
  if (closed_ || !quick_window_address_only_) {
    return;
  }
  auto* window = GetLiveWindow();
  if (!window) {
    return;
  }
  quick_window_address_only_ = false;
  const auto current = window->GetBounds();
  auto bounds = QuickWindowBounds(*browser_->GetProfile(), false);
  if (auto* screen = display::Screen::Get()) {
    const auto work =
        screen->GetDisplayNearestWindow(window->GetNativeWindow()).work_area();
    if (!work.IsEmpty()) {
      bounds.set_origin(current.CenterPoint() -
                        gfx::Vector2d(bounds.width() / 2, bounds.height() / 2));
      bounds.AdjustToFit(work);
    }
  }
  window->SetBounds(bounds);
  PublishQuickWindowInfo();
}

std::unique_ptr<ui::MenuModel> BrowserAdapter::CreateQuickWindowMenu(
    uint32_t kind,
    tabs::TabInterface& tab) {
  if (!IsQuickWindow(*browser_) || !quick_window_menu_request_) {
    return nullptr;
  }
  auto menu = std::make_unique<QuickWindowMenu>();
  const auto target_tab = tab.GetWeakPtr();
  const auto document =
      tab.GetContents()->GetPrimaryMainFrame()->GetWeakDocumentPtr();
  const auto request = quick_window_menu_request_;
  auto queue = base::BindRepeating(
      [](base::WeakPtr<BrowserAdapter> self, uint32_t request,
         base::WeakPtr<tabs::TabInterface> tab,
         content::WeakDocumentPtr document, base::RepeatingClosure action) {
        if (self && self->quick_window_menu_request_ == request) {
          self->quick_window_menu_action_ = base::BindOnce(
              [](base::WeakPtr<BrowserAdapter> self,
                 base::WeakPtr<tabs::TabInterface> tab,
                 content::WeakDocumentPtr document,
                 base::RepeatingClosure action) {
                if (self && !self->closed_ && tab &&
                    self->browser_->GetActiveTabInterface() == tab.get() &&
                    document.AsRenderFrameHostIfValid() ==
                        tab->GetContents()->GetPrimaryMainFrame()) {
                  action.Run();
                }
              },
              self, tab, document, std::move(action));
        }
      },
      weak_factory_.GetWeakPtr(), request, target_tab, document);
  auto& profile = *browser_->GetProfile();
  if (kind == KR_MENU_QUICK_WINDOW_SPACES) {
    auto* window = FindMainWindow(profile);
    const auto* target =
        window ? BrowserView::GetBrowserViewForBrowser(window)->krypton_ui()
               : nullptr;
    const auto& catalog = target ? target->workspaces_ : workspaces_;
    const auto current = target ? target->active_space_ : kDefaultWorkspace;
    for (const auto& space : catalog.spaces) {
      if (CatalogHostsSpace(catalog, profile, space.id)) {
        menu->AddChoice(
            base::UTF8ToUTF16(space.name), space.glyph, space.id == current,
            base::BindRepeating(
                queue,
                base::BindRepeating(&BrowserAdapter::PromoteQuickWindowToSpace,
                                    weak_factory_.GetWeakPtr(), space.id)));
      }
    }
  } else {
    for (const auto& choice : ListSpaceProfiles(profile)) {
      base::RepeatingClosure action;
      if (!choice.owner &&
          tab.GetContents()->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
        action = base::BindRepeating(
            [](base::WeakPtr<BrowserAdapter> self,
               base::WeakPtr<tabs::TabInterface> tab,
               content::WeakDocumentPtr document, const base::FilePath& path) {
              auto* manager = g_browser_process->profile_manager();
                  if (!self || !self->GetLiveWindow() || !tab || !manager) {
                return;
              }
              const auto request = ++self->quick_window_profile_request_;
              manager->LoadProfileByPath(
                  path, /*incognito=*/false,
                  base::BindOnce(
                      [](base::WeakPtr<BrowserAdapter> self,
                         base::WeakPtr<tabs::TabInterface> tab,
                         content::WeakDocumentPtr document, uint64_t request,
                         Profile* profile) {
                        if (!self || !self->GetLiveWindow() || !tab || !profile ||
                            request != self->quick_window_profile_request_ ||
                            tab.get() !=
                                self->browser_->GetActiveTabInterface() ||
                            document.AsRenderFrameHostIfValid() !=
                                tab->GetContents()->GetPrimaryMainFrame()) {
                          return;
                        }
                        if (OpenQuickWindow(
                                *profile,
                                tab->GetContents()->GetLastCommittedURL()) &&
                            self) {
                          if (auto* window = self->GetLiveWindow()) {
                            window->Close();
                          }
                        }
                      },
                      self, tab, document, request));
            },
            weak_factory_.GetWeakPtr(), target_tab, document, choice.path);
      }
      menu->AddChoice(choice.name, kProfileGlyph, choice.owner,
                      action ? base::BindRepeating(queue, std::move(action))
                             : base::RepeatingClosure());
    }
  }
  return menu;
}

void BrowserAdapter::PromoteQuickWindowToSpace(KrSpaceId space) {
  if (!GetLiveWindow() || !IsQuickWindow(*browser_)) {
    return;
  }
  auto* tab = browser_->GetActiveTabInterface();
  if (!tab) {
    return;
  }
  auto& profile = *browser_->GetProfile();
  auto* destination = FindMainWindow(profile);
  if (!destination) {
    if (space && !CatalogHostsSpace(workspaces_, profile, space)) {
      return;
    }
    BrowserWindowCreateParams params(profile, /*from_user_gesture=*/true);
    params.should_trigger_session_restore = false;
    destination = CreateBrowserWindow(std::move(params));
  }
  auto* view = destination ? BrowserView::GetBrowserViewForBrowser(destination)
                           : nullptr;
  auto* target = view ? view->krypton_ui() : nullptr;
  if (!target || !target->GetLiveWindow()) {
    return;
  }
  if (!space) {
    space = target->active_space_;
    if (!target->HostsSpace(space)) {
      space = kDefaultWorkspace;
    }
  }
  if (!target->HostsSpace(space)) {
    return;
  }
  const auto live_target = target->weak_factory_.GetWeakPtr();
  auto* from = browser_->GetTabStripModel();
  auto* to = destination->GetTabStripModel();
  auto* contents = tab->GetContents();
  const int index = from->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return;
  }
  auto detached = from->DetachTabAtForInsertion(index);
  SetWorkspaceForTab(contents, space);
  SetWorkspaceCatalogForTab(contents, target->CatalogKey());
  SetFolderForTab(contents, 0);
  to->InsertDetachedTabAt(to->count(), std::move(detached),
                          AddTabTypes::ADD_ACTIVE);
  if (live_target) {
    live_target->SwitchWorkspace(space);
  }
  if (live_target) {
    if (auto* window = live_target->GetLiveWindow()) {
      window->Show();
    }
  }
}
}  // namespace krypton_ui
