// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_URL_CLEANING_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_URL_CLEANING_H_

#include "url/gurl.h"

namespace krypton_ui {

// Runs the pinned rules locally. The first call parses and compiles the data.
GURL CleanPageLink(GURL url);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_URL_CLEANING_H_
