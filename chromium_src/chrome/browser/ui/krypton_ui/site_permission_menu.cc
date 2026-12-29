// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/site_permission_menu.h"

#include <algorithm>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/site_data_menu_model.h"
#include "chrome/browser/ui/page_info/chrome_page_info_delegate.h"
#include "chrome/browser/ui/page_info/chrome_page_info_ui_delegate.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/browser/permission_settings_registry.h"
#include "components/content_settings/core/common/cookie_controls_enforcement.h"
#include "components/page_info/page_info_ui.h"
#include "components/strings/grit/components_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/menu_model_delegate.h"
#include "ui/menus/simple_menu_model.h"

namespace krypton_ui {
namespace {
// A command names its permission, so a glyph needs no model.
constexpr int kPerType = 64;

int RowCommand(ContentSettingsType type, int place) {
  return SiteDataMenuModel::kPermissionRowFirst +
         static_cast<int>(type) * kPerType + place;
}

bool IsManaged(const PageInfo::PermissionInfo& value) {
  return value.source != content_settings::SettingSource::kUser;
}

class SitePermissionMenu final : public ui::SimpleMenuModel,
                                 public ui::SimpleMenuModel::Delegate,
                                 public PageInfoUI,
                                 public content_settings::Observer,
                                 public content::WebContentsObserver {
 public:
  SitePermissionMenu(BrowserWindowInterface& browser, tabs::TabInterface& tab)
      : SimpleMenuModel(this),
        WebContentsObserver(tab.GetContents()),
        browser_(browser),
        page_url_(tab.GetContents()->GetLastCommittedURL()),
        delegate_(web_contents(), page_url_),
        cookies_(RowCommand(ContentSettingsType::COOKIES, 0), *this) {
    AddSubMenu(cookies_.command,
               l10n_util::GetStringUTF16(
                   IDS_PAGE_INFO_COOKIES_THIRD_PARTY_COOKIES_LABEL),
               &cookies_.menu);
    presenter_ = std::make_unique<PageInfo>(
        std::make_unique<ChromePageInfoDelegate>(web_contents()),
        web_contents(), page_url_);
    settings_.Observe(
        HostContentSettingsMapFactory::GetForProfile(browser_->GetProfile()));
    presenter_->InitializeUiState(this, base::DoNothing());
  }

  ~SitePermissionMenu() override {
    weak_factory_.InvalidateWeakPtrs();
    settings_.Reset();
    if (web_contents()) {
      // Offers to reload the page after a change.
      presenter_->OnUIClosing(nullptr);
    }
  }

  // ui::SimpleMenuModel:
  std::u16string GetSecondaryLabelAt(size_t index) const override {
    const auto* row = Find(GetCommandIdAt(index));
    return row ? row->state : std::u16string();
  }

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdVisible(int command) const override {
    const auto* row = Find(command);
    return row && row->visible;
  }
  bool IsCommandIdEnabled(int command) const override {
    const auto* row = Find(command);
    return row && row->enabled && web_contents() &&
           web_contents()->GetLastCommittedURL() == page_url_;
  }
  bool IsCommandIdChecked(int command) const override {
    const auto* row = Find(command);
    return row && row->on;
  }
  void ExecuteCommand(int command, int) override {
    const auto* row = Find(command);
    if (!row || !row->visible || !IsCommandIdEnabled(command)) {
      return;
    }
    if (row == &cookies_) {
      presenter_->OnThirdPartyToggleClicked(
          /*block_third_party_cookies=*/cookies_.on);
      return;
    }
    auto value = row->value;
    if (std::holds_alternative<ContentSetting>(value.default_setting)) {
      PageInfoUI::ToggleBetweenAllowAndBlock(value);
    } else {
      const auto* definition =
          content_settings::PermissionSettingsRegistry::GetInstance()->Get(
              value.type);
      value.setting = definition->delegate().ToPermissionSetting(
          row->on ? CONTENT_SETTING_BLOCK : CONTENT_SETTING_ALLOW);
      value.is_one_time = false;
    }
    presenter_->OnSitePermissionChanged(
        value.type, value.setting, value.requesting_origin, value.is_one_time);
  }

 private:
  struct Row {
    Row(int command, SitePermissionMenu& owner)
        : command(command), menu(&owner) {
      menu.AddCheckItem(command + SiteDataMenuModel::kPermissionToggle, {});
    }
    const int command;
    ui::SimpleMenuModel menu;
    PageInfo::PermissionInfo value;
    std::u16string state;
    bool visible = false, enabled = false, on = false;
  };

  const Row* Find(int command) const {
    if (command >= SiteDataMenuModel::kPermissionToggleFirst) {
      command -= SiteDataMenuModel::kPermissionToggle;
    }
    if (command == cookies_.command) {
      return &cookies_;
    }
    const auto found = std::ranges::find(
        rows_, command, [](const auto& row) { return row->command; });
    return found == rows_.end() ? nullptr : found->get();
  }

  Row* RowFor(const PageInfo::PermissionInfo& value) {
    int place = 0;
    for (const auto& row : rows_) {
      if (row->value.type != value.type) {
        continue;
      }
      if (row->value.requesting_origin == value.requesting_origin) {
        return row.get();
      }
      ++place;
    }
    // The menu shows the rows it had when it opened.
    if (complete_ || place == kPerType) {
      return nullptr;
    }
    auto& row = rows_.emplace_back(
        std::make_unique<Row>(RowCommand(value.type, place), *this));
    AddSubMenu(row->command, PageInfoUI::PermissionTypeToUIString(value.type),
               &row->menu);
    return row.get();
  }

  // PageInfoUI:
  void SetCookieInfo(const CookiesInfo& value) override {
    cookies_.visible = value.controls_state != CookieControlsState::kHidden;
    cookies_.enabled =
        value.enforcement == CookieControlsEnforcement::kNoEnforcement;
    cookies_.on = value.controls_state == CookieControlsState::kAllowed3pc;
    cookies_.state = l10n_util::GetStringUTF16(
        cookies_.on ? IDS_PAGE_INFO_STATE_TEXT_ALLOWED
                    : IDS_PAGE_INFO_STATE_TEXT_NOT_ALLOWED);
    Changed();
  }
  void SetPermissionInfo(const PermissionInfoList& values,
                         ChosenObjectInfoList) override {
    for (auto& row : rows_) {
      row->visible = false;
    }
    for (const auto& value : values) {
      // Has no simple allow and block.
      if (value.type == ContentSettingsType::CAPTURED_SURFACE_CONTROL) {
        continue;
      }
      auto* row = RowFor(value);
      if (!row) {
        continue;
      }
      row->value = value;
      row->visible = true;
      row->enabled = !IsManaged(value);
      row->on = PageInfoUI::IsToggleOn(value);
      row->state = PageInfoUI::PermissionStateToUIString(&delegate_, value);
    }
    complete_ = true;
    Changed();
  }

  // content_settings::Observer:
  void OnContentSettingChanged(const ContentSettingsPattern&,
                               const ContentSettingsPattern&,
                               ContentSettingsTypeSet) override {
    if (refresh_pending_) {
      return;
    }
    auto* view = BrowserView::GetBrowserViewForBrowser(&*browser_);
    if (view && view->krypton_ui()) {
      refresh_pending_ = true;
      std::ignore = view->krypton_ui()->session().Defer(base::BindOnce(
          &SitePermissionMenu::Refresh, weak_factory_.GetWeakPtr()));
    }
  }
  void Refresh() {
    refresh_pending_ = false;
    if (web_contents() && !web_contents()->IsBeingDestroyed()) {
      presenter_->UpdatePermissions();
    }
  }
  // The rows' submenus are what an open menu listens to.
  void Changed() {
    if (auto* menu = cookies_.menu.menu_model_delegate()) {
      menu->OnMenuStructureChanged();
    }
  }

  const raw_ref<BrowserWindowInterface> browser_;
  const GURL page_url_;
  ChromePageInfoUiDelegate delegate_;
  Row cookies_;
  std::vector<std::unique_ptr<Row>> rows_;
  std::unique_ptr<PageInfo> presenter_;
  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      settings_{this};
  bool complete_ = false;
  bool refresh_pending_ = false;
  base::WeakPtrFactory<SitePermissionMenu> weak_factory_{this};
};
}  // namespace

std::unique_ptr<ui::MenuModel> CreateSitePermissionMenu(
    BrowserWindowInterface& browser,
    tabs::TabInterface& tab) {
  if (!tab.GetContents()->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    return nullptr;
  }
  return std::make_unique<SitePermissionMenu>(browser, tab);
}

std::string_view SitePermissionGlyph(int command) {
  if (command < SiteDataMenuModel::kPermissionRowFirst ||
      command >= SiteDataMenuModel::kPermissionToggleFirst) {
    return {};
  }
  switch (static_cast<ContentSettingsType>(
      (command - SiteDataMenuModel::kPermissionRowFirst) / kPerType)) {
    case ContentSettingsType::COOKIES:
      return "\uEA18";  // Shield
    case ContentSettingsType::GEOLOCATION:
    case ContentSettingsType::GEOLOCATION_WITH_OPTIONS:
      return "\uE81D";
    case ContentSettingsType::MEDIASTREAM_CAMERA:
    case ContentSettingsType::CAMERA_PAN_TILT_ZOOM:
      return "\uE714";
    case ContentSettingsType::MEDIASTREAM_MIC:
      return "\uE720";
    case ContentSettingsType::NOTIFICATIONS:
      return "\uEA8F";
    case ContentSettingsType::SOUND:
      return "\uE767";
    case ContentSettingsType::CLIPBOARD_READ_WRITE:
      return "\uE77F";
    case ContentSettingsType::BLUETOOTH_SCANNING:
    case ContentSettingsType::BLUETOOTH_GUARD:
      return "\uE702";
    case ContentSettingsType::USB_GUARD:
    case ContentSettingsType::SERIAL_GUARD:
    case ContentSettingsType::HID_GUARD:
      return "\uE88E";
    case ContentSettingsType::POPUPS:
    case ContentSettingsType::WINDOW_MANAGEMENT:
    case ContentSettingsType::AUTO_PICTURE_IN_PICTURE:
      return "\uE78B";
    case ContentSettingsType::AUTOMATIC_DOWNLOADS:
      return "\uE896";
    case ContentSettingsType::IMAGES:
      return "\uEC87";
    case ContentSettingsType::JAVASCRIPT:
    case ContentSettingsType::JAVASCRIPT_JIT:
      return "\uE943";
    case ContentSettingsType::FILE_SYSTEM_WRITE_GUARD:
      return "\uE8DE";
    default:
      return "\uE8D7";  // Key
  }
}
}  // namespace krypton_ui
