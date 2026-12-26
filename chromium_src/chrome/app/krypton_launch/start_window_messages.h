// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_MESSAGES_H_
#define CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_MESSAGES_H_

#include <windows.h>

namespace krypton_launch {

// chrome.exe owns the start window and krypton.dll the browser, in one process.
// They share no code, so the browser finds the window by class and process and
// drives it with posted messages. It never waits for an answer.
//
// The page's half of the start window receives the messages: it is created
// first and always leaves last.
inline constexpr wchar_t kStartWindowClass[] = L"Krypton_StartWindow";
inline constexpr wchar_t kStartWindowFrameClass[] = L"Krypton_StartWindowFrame";

// The page colour in the drawing (0xFFRRGGBB); absent when the page looks like
// the frame, as a new tab does.
inline constexpr wchar_t kStartWindowPageColor[] = L"Krypton_PageColor";

enum StartWindowMessage : UINT {
  // WPARAM: the browser window to stay directly above. Sent before it shows.
  kStartWindowAdopt = WM_APP + 1,
  // The real controls are on screen: fade the drawn ones out.
  kStartWindowControlsReady,
  // The real page has painted: fade the drawn one out.
  kStartWindowPageReady,
  // Leave at once.
  kStartWindowCancel,
};

}  // namespace krypton_launch

#endif  // CHROME_APP_KRYPTON_LAUNCH_START_WINDOW_MESSAGES_H_
