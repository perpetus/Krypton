// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/problem_store.h"

#include <optional>
#include <utility>
#include <vector>

#include "base/debug/dump_without_crashing.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/path_service.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/crash_upload_list/helium_crash_reporting.h"
#include "chrome/browser/ui/krypton_ui/problem_prefs.h"
#include "chrome/browser/ui/krypton_ui/problem_report.h"
#include "chrome/common/chrome_paths.h"
#include "components/crash/core/common/crash_key.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace krypton_ui {
namespace {

constexpr base::FilePath::CharType kFileName[] =
    FILE_PATH_LITERAL("Interface Problem");
constexpr size_t kMaxFileSize = 64 * 1024;
constexpr size_t kMaxMuted = 100;

constexpr char kOutcome[] = "outcome";
constexpr char kSummary[] = "summary";
constexpr char kLocation[] = "location";
constexpr char kStack[] = "stack";
constexpr char kWarnings[] = "warnings";

// Null when the user data folder is unknown.
base::FilePath StorePath() {
  base::FilePath folder;
  return base::PathService::Get(chrome::DIR_USER_DATA, &folder)
             ? folder.Append(kFileName)
             : base::FilePath();
}

base::ListValue ToList(const std::vector<std::string>& lines) {
  base::ListValue list;
  for (const auto& line : lines) {
    list.Append(line);
  }
  return list;
}

std::vector<std::string> FromList(const base::DictValue& values,
                                  std::string_view key) {
  std::vector<std::string> lines;
  if (const auto* list = values.FindList(key)) {
    for (const auto& line : *list) {
      if (line.is_string()) {
        lines.push_back(line.GetString());
      }
    }
  }
  return lines;
}

std::string Serialize(const ProblemReport& report) {
  base::DictValue values;
  values.Set(kOutcome, static_cast<int>(report.outcome));
  values.Set(kSummary, report.summary);
  values.Set(kLocation, report.location);
  values.Set(kStack, ToList(report.stack));
  values.Set(kWarnings, ToList(report.warnings));
  return base::WriteJson(values).value_or(std::string());
}

std::unique_ptr<ProblemReport> Parse(std::string_view text) {
  const auto values =
      base::JSONReader::ReadDict(text, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  const auto* location = values ? values->FindString(kLocation) : nullptr;
  if (!location || location->empty()) {
    return nullptr;
  }
  auto report = std::make_unique<ProblemReport>();
  const int outcome = values->FindInt(kOutcome).value_or(0);
  if (outcome == static_cast<int>(ProblemOutcome::kInterfaceClosed) ||
      outcome == static_cast<int>(ProblemOutcome::kBrowserClosed)) {
    report->outcome = static_cast<ProblemOutcome>(outcome);
  }
  report->location = *location;
  if (const auto* summary = values->FindString(kSummary)) {
    report->summary = *summary;
  }
  report->stack = FromList(*values, kStack);
  report->warnings = FromList(*values, kWarnings);
  return report;
}

void Write(const base::FilePath& path, const std::string& text) {
  base::ImportantFileWriter::WriteFileAtomically(path, text);
}

std::unique_ptr<ProblemReport> Take(const base::FilePath& path) {
  std::string text;
  const bool read =
      base::ReadFileToStringWithMaxSize(path, &text, kMaxFileSize);
  base::DeleteFile(path);
  return read ? Parse(text) : nullptr;
}

bool CanDump() {
  return !helium::UploadsDisabledByPolicy() &&
         helium::GetCrashReportingMode() !=
             helium::CrashReportingMode::kDisabled;
}

}  // namespace

bool RecordProblem(ProblemReport report) {
  // Also names the problem in later crash reports of this run.
  static crash_reporter::CrashKeyString<200> place(
      "sentry[tags][interface_problem]");
  place.Set(report.location);

  static bool recorded = false;
  const bool closing = report.outcome == ProblemOutcome::kBrowserClosed;
  if ((recorded && !closing) || IsProblemMuted(report.location)) {
    return false;
  }
  const auto path = StorePath();
  if (path.empty()) {
    return false;
  }
  recorded = true;
  auto text = Serialize(report);
  if (closing) {
    // The browser ends when this returns, so there's no other thread to ask.
    Write(path, text);
    return true;
  }
  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(&Write, path, std::move(text)));
  if (CanDump()) {
    base::debug::DumpWithoutCrashing(FROM_HERE, base::TimeDelta());
  }
  return true;
}

void TakeRecordedProblem(
    base::OnceCallback<void(std::unique_ptr<ProblemReport>)> callback) {
  const auto path = StorePath();
  if (path.empty()) {
    std::move(callback).Run(nullptr);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&Take, path), std::move(callback));
}

bool IsProblemMuted(std::string_view location) {
  return g_browser_process->local_state()
      ->GetList(kMutedProblemsPref)
      .contains(location);
}

void MuteProblem(std::string_view location) {
  if (IsProblemMuted(location)) {
    return;
  }
  ScopedListPrefUpdate update(g_browser_process->local_state(),
                              kMutedProblemsPref);
  // Locations change between versions, so the oldest ones no longer exist.
  while (update->size() >= kMaxMuted) {
    update->erase(update->begin());
  }
  update->Append(location);
}

}  // namespace krypton_ui
