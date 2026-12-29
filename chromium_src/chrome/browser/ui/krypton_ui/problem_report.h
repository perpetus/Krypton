// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_REPORT_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_REPORT_H_

#include <optional>
#include <string>
#include <vector>

#include "krypton_ui/abi/problems.h"

class GURL;

namespace krypton_ui {

// What a failure in the interface's own code took with it. Saved to disk, so
// keep the values.
enum class ProblemOutcome {
  kRecovered = 0,
  kInterfaceClosed = 1,  // In one window, until the browser restarts.
  kBrowserClosed = 2,
};

struct ProblemReport {
  ProblemReport();
  ProblemReport(ProblemReport&&);
  ProblemReport& operator=(ProblemReport&&);
  ~ProblemReport();

  ProblemOutcome outcome = ProblemOutcome::kRecovered;
  std::string summary;
  std::string location;               // Identifies the problem.
  std::vector<std::string> stack;     // Innermost first.
  std::vector<std::string> warnings;  // Oldest first.
};

// Nothing for a malformed record or one without a location.
[[nodiscard]] std::optional<ProblemReport> CopyProblemReport(
    const KrProblemReport* record);

// GitHub's new-issue page with this report already filled in. The user reads
// and submits it there.
[[nodiscard]] GURL ProblemIssueUrl(ProblemReport report);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_PROBLEM_REPORT_H_
