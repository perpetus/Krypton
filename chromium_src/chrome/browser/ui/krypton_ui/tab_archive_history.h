// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_HISTORY_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_HISTORY_H_

#include "base/functional/callback_forward.h"

class Profile;
namespace base {
class Time;
}

namespace krypton_ui {

void ClearTabArchiveHistory(Profile& profile,
                            base::Time begin,
                            base::Time end,
                            base::OnceCallback<void(bool)> done);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_HISTORY_H_
