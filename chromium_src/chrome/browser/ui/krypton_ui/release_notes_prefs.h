// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_RELEASE_NOTES_PREFS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_RELEASE_NOTES_PREFS_H_

namespace krypton_ui {

inline constexpr char kShowReleaseNotesPref[] = "krypton_ui.show_release_notes";
inline constexpr char kLastReleaseNotesVersionPref[] =
    "krypton_ui.last_release_notes_version";

inline constexpr char kReleaseNotesUrl[] = "https://krypton.run/whats-new/";
inline constexpr char kSkipReleaseNotes[] = "krypton-skip-release-notes";

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_RELEASE_NOTES_PREFS_H_
