// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_STORE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_STORE_H_

#include <memory>
#include <string>
#include <string_view>

#include "base/functional/callback_forward.h"

namespace krypton_ui {

struct ProblemReport;

// Keeps a run's first problem for the next start, when the interface works
// again and can offer it. A problem that closes the browser replaces it and is
// on disk before this returns. Takes a crash dump of the others, which the
// crash reporting setting then governs like any crash. False when nothing was
// kept: the user muted the problem, or this run already has one.
bool RecordProblem(ProblemReport report);

// Hands over the problem the last run kept, or null, and forgets it.
void TakeRecordedProblem(
    base::OnceCallback<void(std::unique_ptr<ProblemReport>)> callback);

[[nodiscard]] bool IsProblemMuted(std::string_view location);
void MuteProblem(std::string_view location);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_STORE_H_
