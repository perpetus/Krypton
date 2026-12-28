// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_LINUX_HOST_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_LINUX_HOST_H_

#include <cstdint>
#include <string>

#include "base/callback_list.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "krypton_ui/abi/linux.h"
#include "ui/base/clipboard/clipboard_sequence_number_token.h"

namespace krypton_ui {

// What the browser and the loaded interface do for each other once per process
// on Linux. The browser keeps the only clipboard connection, because the window
// system may tell just one connection of a program what was copied or dragged.
class LinuxHost {
 public:
  // `connect` is null for a module that doesn't have it. That one does
  // everything itself, and module() is empty.
  explicit LinuxHost(KrUiConnectLinuxFn connect);
  LinuxHost(const LinuxHost&) = delete;
  LinuxHost& operator=(const LinuxHost&) = delete;
  ~LinuxHost();

  [[nodiscard]] const KrLinuxModule& module() const { return module_; }

 private:
  // KrLinuxHost:
  static uint64_t ClipboardRevision(void* self);
  static void ReadClipboardText(void* self,
                                KrLinuxTextFn receive,
                                void* context);
  static void WriteClipboardText(void* self, KrStr text);

  void PassText(KrLinuxTextFn receive, void* context, std::u16string text);
  void PassReducedMotion();

  KrLinuxModule module_{};
  ui::ClipboardSequenceNumberToken clipboard_;
  uint64_t clipboard_revision_ = 0;
  base::CallbackListSubscription animations_subscription_;
  SEQUENCE_CHECKER(sequence_checker_);
  base::WeakPtrFactory<LinuxHost> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_LINUX_HOST_H_
