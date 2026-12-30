// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_settings.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "build/build_config.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi.h"
#include "chrome/browser/ui/krypton_ui/layout_prefs.h"
#include "chrome/browser/ui/krypton_ui/tab_archive_prefs.h"
#include "components/prefs/pref_service.h"

namespace krypton_ui {
namespace {

enum class Form {
  kLayoutBits,
  kAppearanceBits,
  kNumber,
  kSwitch,
  kText,
};

struct Setting {
  uint32_t number;
  Form form;
  // The mask of the bits, or the highest number.
  uint32_t limit;
  // Nothing for bits, which have a preference of their own.
  const char* pref = nullptr;
  // The lowest number besides 0.
  uint32_t lowest = 0;
};

constexpr size_t kMaxTextBytes = 128;

constexpr uint64_t kAllDevices = 1;
#if BUILDFLAG(IS_WIN)
constexpr uint64_t kThisSystem = 2;
#elif BUILDFLAG(IS_MAC)
constexpr uint64_t kThisSystem = 3;
#else
constexpr uint64_t kThisSystem = 4;
#endif

// Never change or reuse a number.
constexpr Setting kSettings[] = {
    {10, Form::kLayoutBits,
     KR_LAYOUT_TOOLBAR_SINGLE | KR_LAYOUT_TOOLBAR_COLLAPSED |
         KR_LAYOUT_SIDEBAR_ICON_ONLY | KR_LAYOUT_TABS_CLASSIC |
         KR_LAYOUT_TABS_COMPACT | KR_LAYOUT_TABS_DYNAMIC |
         KR_LAYOUT_NARROW_SIDEBAR_RAIL},
    {11, Form::kLayoutBits, KR_LAYOUT_SIDEBAR_RIGHT},
    {12, Form::kLayoutBits,
     KR_LAYOUT_CENTERED_ADDRESS | KR_LAYOUT_MINIMAL_ADDRESS},
    {13, Form::kLayoutBits,
     KR_LAYOUT_COMPACT_HIDE_SIDEBAR | KR_LAYOUT_COMPACT_HIDE_TOOLBAR |
         KR_LAYOUT_COMPACT_TARGETS_EXPLICIT | KR_LAYOUT_FRAMELESS_MODE},
    {14, Form::kLayoutBits,
     KR_LAYOUT_SQUARE_FRAME | KR_LAYOUT_COMPACT_PAGE_BORDERS |
         KR_LAYOUT_MINIMAL_MARGINS},
    {15, Form::kLayoutBits, KR_LAYOUT_WORKSPACE_SWIPE},
    {16, Form::kLayoutBits, KR_LAYOUT_MIDDLE_CLICK_SLEEP},
    {17, Form::kLayoutBits, KR_LAYOUT_EXTERNAL_LINKS_IN_MAIN},
    {18, Form::kLayoutBits, KR_LAYOUT_GLANCE_SHIFT_CLICK_OFF},
    {19, Form::kLayoutBits, KR_LAYOUT_GLANCE_CROSS_SITE_OFF},
    {20, Form::kLayoutBits, KR_LAYOUT_SEAMLESS_TOOLBAR},
    {21, Form::kLayoutBits, KR_LAYOUT_NEW_TABS_AT_END},
    {30, Form::kNumber, KR_COLOR_DARK, kColorSchemePref},
    {31, Form::kNumber, KR_ICON_PACK_RADIX, kIconPackPref},
    {32, Form::kNumber, KR_CORNER_STYLE_ROUND, kCornerStylePref},
    {33, Form::kNumber, KR_ROW_HEIGHT_SPACIOUS, kRowHeightPref},
    {34, Form::kNumber, KR_REDUCE_MOTION_NEVER, kReduceMotionPref},
    {35, Form::kNumber, KR_ANIMATION_SPEED_QUICK, kAnimationSpeedPref},
    {36, Form::kNumber, 20, kInterfaceFontSizePref, 11},
    {37, Form::kAppearanceBits, KR_APPEARANCE_HIDE_HOVER_IMAGES},
    {38, Form::kAppearanceBits, KR_APPEARANCE_HIDE_HOVER_MEMORY},
    {39, Form::kAppearanceBits,
     KR_APPEARANCE_ATTACHED_SEARCH_BAR |
         KR_APPEARANCE_SEARCH_BAR_FLOATING_ON_TYPE |
         KR_APPEARANCE_SEARCH_BAR_MENU_BACKDROP},
    {40, Form::kAppearanceBits, KR_APPEARANCE_NEW_TAB_PAGE},
    {41, Form::kAppearanceBits, KR_APPEARANCE_SWITCHER_AWAKE_ONLY},
    {42, Form::kAppearanceBits, KR_APPEARANCE_FULL_COLOR_SLEEPING_TABS},
    {43, Form::kAppearanceBits, KR_APPEARANCE_HIDE_SHADOWS},
    {44, Form::kAppearanceBits, KR_APPEARANCE_HIDE_ADDRESS_GLOW},
    {50, Form::kNumber, kLastArchiveInactiveTabsValue,
     kArchiveInactiveTabsPref},
    {51, Form::kSwitch, 1, kSplitFullAddressPref},
};

// Those that depend on what the system offers.
constexpr Setting kSystemSettings[] = {
    {10, Form::kNumber, KR_WINDOW_MATERIAL_ACRYLIC, kWindowMaterialPref},
    {11, Form::kNumber, KR_MENU_MATERIAL_ACRYLIC_THIN, kMenuMaterialPref},
    {12, Form::kNumber, KR_GLASS_QUALITY, kGlassModePref},
    {13, Form::kText, 0, kInterfaceFontPref},
    {14, Form::kNumber, 100, kChromeOpacityPref, 30},
    {15, Form::kLayoutBits, KR_LAYOUT_QUICK_WINDOW_GLOBAL_SHORTCUT_OFF},
    {16, Form::kAppearanceBits, KR_APPEARANCE_SHORTCUT_SYMBOLS},
};

struct Group {
  uint64_t id;
  base::span<const Setting> settings;
};

constexpr Group kGroups[] = {
    {kAllDevices, kSettings},
    {kThisSystem, kSystemSettings},
};

struct Flags {
  uint32_t layout;
  uint32_t appearance;
};

Flags ReadFlags(const PrefService& prefs) {
  return {static_cast<uint32_t>(prefs.GetInteger(kLayoutFlagsPref)),
          static_cast<uint32_t>(prefs.GetInteger(kAppearanceFlagsPref))};
}

bool IsValidNumber(const Setting& setting, uint32_t value) {
  return value == 0 || (value >= setting.lowest && value <= setting.limit);
}

std::string ReadSetting(const PrefService& prefs,
                        const Setting& setting,
                        const Flags& flags) {
  switch (setting.form) {
    case Form::kLayoutBits:
      return base::NumberToString(flags.layout & setting.limit);
    case Form::kAppearanceBits:
      return base::NumberToString(flags.appearance & setting.limit);
    case Form::kNumber: {
      const auto value =
          static_cast<uint32_t>(std::max(0, prefs.GetInteger(setting.pref)));
      return base::NumberToString(IsValidNumber(setting, value) ? value : 0);
    }
    case Form::kSwitch:
      return prefs.GetBoolean(setting.pref) ? "1" : "0";
    case Form::kText:
      return prefs.GetString(setting.pref);
  }
}

bool IsValidText(std::string_view text) {
  return text.size() <= kMaxTextBytes && base::IsStringUTF8(text) &&
         std::ranges::none_of(text, base::IsAsciiControl<char>);
}

void WriteSetting(PrefService& prefs,
                  const Setting& setting,
                  const std::string& text,
                  Flags& flags) {
  if (setting.form == Form::kText) {
    if (IsValidText(text)) {
      prefs.SetString(setting.pref, text);
    }
    return;
  }
  uint32_t value = 0;
  if (!base::StringToUint(text, &value)) {
    return;
  }
  const bool has_only_its_bits = (value & ~setting.limit) == 0;
  switch (setting.form) {
    case Form::kLayoutBits:
      if (has_only_its_bits) {
        flags.layout = (flags.layout & ~setting.limit) | value;
      }
      return;
    case Form::kAppearanceBits:
      if (has_only_its_bits) {
        flags.appearance = (flags.appearance & ~setting.limit) | value;
      }
      return;
    case Form::kNumber:
      if (IsValidNumber(setting, value)) {
        prefs.SetInteger(setting.pref, static_cast<int>(value));
      }
      return;
    case Form::kSwitch:
      if (value <= 1) {
        prefs.SetBoolean(setting.pref, value == 1);
      }
      return;
    case Form::kText:
      return;
  }
}

}  // namespace

SyncList ReadSyncSettings(const PrefService& prefs) {
  const Flags flags = ReadFlags(prefs);
  SyncList list;
  for (const Group& group : kGroups) {
    SyncItem& item = list.items.emplace_back();
    item.id = group.id;
    for (const Setting& setting : group.settings) {
      item.fields.emplace(setting.number, ReadSetting(prefs, setting, flags));
    }
  }
  return list;
}

void WriteSyncSettings(PrefService& prefs, const SyncList& settings) {
  Flags flags = ReadFlags(prefs);
  for (const Group& group : kGroups) {
    const auto item =
        std::ranges::find(settings.items, group.id, &SyncItem::id);
    if (item == settings.items.end()) {
      continue;
    }
    for (const Setting& setting : group.settings) {
      if (const auto field = item->fields.find(setting.number);
          field != item->fields.end()) {
        WriteSetting(prefs, setting, field->second, flags);
      }
    }
  }
  prefs.SetInteger(kAppearanceFlagsPref, static_cast<int>(flags.appearance));
  KrLayoutPrefs layout = ReadLayoutPrefs(prefs);
  layout.flags = flags.layout;
  WriteLayoutPrefs(prefs, layout);
}

std::vector<const char*> SyncSettingsPrefs() {
  std::vector<const char*> prefs{kLayoutFlagsPref, kAppearanceFlagsPref};
  for (const Group& group : kGroups) {
    for (const Setting& setting : group.settings) {
      if (setting.pref) {
        prefs.push_back(setting.pref);
      }
    }
  }
  return prefs;
}

}  // namespace krypton_ui
