// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_APP_KRYPTON_PROGRAM_NAMES_HELPER_PROGRAM_H_
#define CHROME_APP_KRYPTON_PROGRAM_NAMES_HELPER_PROGRAM_H_

#include "base/files/file_path.h"

namespace krypton_program_names {

// The program that child processes run as: the browser's own file, started with
// a capital letter in its name.
//
// Some graphics drivers keep one saved shader cache per program name, spelled
// as the program was started, and load all of it when a process first draws.
// The other spelling keeps the shaders of web pages out of the browser's cache.
// Windows itself goes by the name on disk, so Task Manager still sees one name
// and shows every process under the browser. It wouldn't with a second file.
//
// Empty if the spelling doesn't lead to the running browser, as in a folder
// that tells upper and lower case apart. Children then use the browser's own
// path.
base::FilePath HelperProgram();

}  // namespace krypton_program_names

#endif  // CHROME_APP_KRYPTON_PROGRAM_NAMES_HELPER_PROGRAM_H_
