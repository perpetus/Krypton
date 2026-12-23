// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_INBOX_PREFS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_INBOX_PREFS_H_

class PrefRegistrySimple;
class PrefService;

namespace krypton_ui {

// Nothing is read from a mailbox until both are true. "Enabled" alone only
// lets a hover offer the feature; turning it off also stops the offer.
inline constexpr char kInboxPreviewsEnabledPref[] =
    "krypton_ui.inbox_previews.enabled";
inline constexpr char kInboxPreviewsPromptedPref[] =
    "krypton_ui.inbox_previews.prompted";
// The account position picked in a preview, 0 to 4. Keys hold a container id
// and the position in the tab's address, never an email address.
inline constexpr char kInboxAccountsPref[] =
    "krypton_ui.inbox_previews.accounts";

void RegisterInboxPrefs(PrefRegistrySimple& registry);
[[nodiscard]] bool InboxPreviewsOffered(const PrefService& prefs);
[[nodiscard]] bool InboxPreviewsActive(const PrefService& prefs);
// Off also counts as an answer, so the offer does not come back by itself.
void SetInboxPreviewsActive(PrefService& prefs, bool active);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_INBOX_PREFS_H_
