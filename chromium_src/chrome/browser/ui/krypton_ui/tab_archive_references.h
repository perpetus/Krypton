// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_REFERENCES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_REFERENCES_H_

#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback_forward.h"
#include "base/memory/scoped_refptr.h"

class Profile;
namespace base {
class SequencedTaskRunner;
}

namespace krypton_ui {

scoped_refptr<base::SequencedTaskRunner> GetTabArchiveTaskRunner(
    Profile& profile);

// Failure returns nullopt so callers can skip destructive orphan cleanup.
void ReadArchiveContainerReferences(
    Profile& profile,
    base::OnceCallback<void(std::optional<std::vector<std::string>>)> done);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_REFERENCES_H_
