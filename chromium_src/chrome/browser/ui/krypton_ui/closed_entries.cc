// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/closed_entries.h"

#include <algorithm>
#include <functional>
#include <memory>

#include "base/i18n/time_formatting.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/grit/generated_resources.h"
#include "components/sessions/core/serialized_navigation_entry.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/l10n/time_format.h"
#include "ui/gfx/text_elider.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {

using sessions::tab_restore::Entry;
using sessions::tab_restore::Tab;
using sessions::tab_restore::Type;
using sessions::tab_restore::Window;

// Keeps a long title from pushing the number of tabs out of the menu.
constexpr size_t kWindowTitleLength = 40;

const sessions::SerializedNavigationEntry& CurrentPage(const Tab& tab) {
  return tab.navigations.at(tab.normalized_navigation_index());
}

const GURL& CurrentUrl(const std::unique_ptr<Tab>& tab) {
  return CurrentPage(*tab).virtual_url();
}

bool HaveSameTabs(const Window& a, const Window& b) {
  return std::ranges::equal(a.tabs, b.tabs, std::ranges::equal_to(),
                            &CurrentUrl, &CurrentUrl);
}

bool IsRepeatedWindow(const Entry& entry, const std::vector<Entry*>& listed) {
  if (entry.type != Type::WINDOW) {
    return false;
  }
  return std::ranges::any_of(listed, [&](const Entry* other) {
    return other->type == Type::WINDOW &&
           HaveSameTabs(static_cast<const Window&>(entry),
                        static_cast<const Window&>(*other));
  });
}

}  // namespace

std::vector<Entry*> ListClosedEntries(
    const sessions::TabRestoreService& service,
    size_t limit) {
  std::vector<Entry*> listed;
  for (const auto& entry : service.entries()) {
    if (!IsRepeatedWindow(*entry, listed)) {
      listed.push_back(entry.get());
    }
  }
  // Entries of the last session follow this one's. An unknown time is the
  // null time, which sorts last.
  std::ranges::stable_sort(listed, std::ranges::greater(), &Entry::timestamp);
  if (listed.size() > limit) {
    listed.resize(limit);
  }
  return listed;
}

std::u16string ClosedDay(base::Time closed, base::Time midnight_today) {
  if (closed.is_null()) {
    return std::u16string();
  }
  const std::u16string relative =
      ui::TimeFormat::RelativeDate(closed, midnight_today);
  return relative.empty() ? base::TimeFormatFriendlyDate(closed) : relative;
}

std::u16string ClosedWindowLabel(const Window& window) {
  const std::u16string count = l10n_util::GetPluralStringFUTF16(
      IDS_RECENTLY_CLOSED_WINDOW, static_cast<int>(window.tabs.size()));
  std::u16string title = base::UTF8ToUTF16(window.user_title);
  if (title.empty() && !window.tabs.empty()) {
    const size_t selected = static_cast<size_t>(
        std::clamp<int>(window.selected_tab_index, 0,
                        static_cast<int>(window.tabs.size()) - 1));
    const auto& page = CurrentPage(*window.tabs[selected]);
    title = page.title().empty() ? base::UTF8ToUTF16(page.virtual_url().spec())
                                 : page.title();
  }
  if (title.empty()) {
    return count;
  }
  return base::StrCat(
      {gfx::TruncateString(title, kWindowTitleLength, gfx::WORD_BREAK),
       u" \u00B7 ", count});
}

}  // namespace krypton_ui
