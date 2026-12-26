// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_PROGRAM_NAMES_HELPER_PROGRAM_H_
#define CHROME_APP_KRYPTON_PROGRAM_NAMES_HELPER_PROGRAM_H_

#include "base/files/file_path.h"

namespace krypton_program_names {

// The program that child processes run as: krypton-helper.exe beside
// krypton.dll. Empty if it's missing or isn't the same file as the running
// browser, whose own name then serves for children too.
//
// It has to be the same file under a second name. The sandbox writes to a new
// child at the addresses of its own variables, and Windows chooses where to
// load a program once per file, so a copy would end up somewhere else.
base::FilePath HelperProgram();

}  // namespace krypton_program_names

#endif  // CHROME_APP_KRYPTON_PROGRAM_NAMES_HELPER_PROGRAM_H_
