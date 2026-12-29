// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/problem_report.h"

#include <string_view>
#include <utility>

#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/version_info/version_info.h"
#include "build/build_config.h"
#include "chrome/browser/ui/krypton_ui/module.h"
#include "content/public/browser/gpu_data_manager.h"
#include "gpu/config/gpu_info.h"
#include "net/base/url_util.h"
#include "url/gurl.h"

#if BUILDFLAG(IS_WIN)
#include "base/win/windows_version.h"
#else
#include "base/system/sys_info.h"
#endif
#if BUILDFLAG(IS_LINUX)
#include "base/linux_util.h"
#endif

namespace krypton_ui {
namespace {

constexpr size_t kMaxLine = 300;
constexpr size_t kMaxStackLines = 32;
constexpr size_t kMaxWarnings = 20;
// GitHub refuses addresses past about 8 KB. Someone who isn't signed in goes
// through its sign-in page, which escapes the whole address a second time.
constexpr size_t kMaxUrl = 4500;

#if BUILDFLAG(IS_WIN)
constexpr char kNewIssueUrl[] =
    "https://github.com/perpetus/krypton-windows/issues/new";
#elif BUILDFLAG(IS_MAC)
constexpr char kNewIssueUrl[] =
    "https://github.com/perpetus/krypton-macos/issues/new";
#else
constexpr char kNewIssueUrl[] =
    "https://github.com/perpetus/krypton-linux/issues/new";
#endif

// One line that can't end the code block it goes into.
std::string Line(std::string_view text) {
  std::string line;
  base::TruncateUTF8ToByteSize(base::TrimWhitespaceASCII(text, base::TRIM_ALL),
                               kMaxLine, &line);
  base::ReplaceChars(line, "`", "'", &line);
  base::ReplaceChars(line, "\r\n", " ", &line);
  return line;
}

std::vector<std::string> Lines(KrStr text) {
  std::vector<std::string> lines;
  if (!text.size) {
    return lines;
  }
  for (const auto line : base::SplitStringPiece(
           std::string_view(text.data, text.size), "\n", base::TRIM_WHITESPACE,
           base::SPLIT_WANT_NONEMPTY)) {
    lines.push_back(Line(line));
  }
  return lines;
}

bool Readable(KrStr text) {
  return (text.data || !text.size) &&
         base::IsStringUTF8(std::string_view(text.data, text.size));
}

std::string SystemVersion() {
#if BUILDFLAG(IS_WIN)
  constexpr uint32_t kFirstWindows11Build = 22000;
  const auto* info = base::win::OSInfo::GetInstance();
  const auto& version = info->version_number();
  return base::StringPrintf("Windows %s %s (build %u.%u)",
                            version.build >= kFirstWindows11Build ? "11" : "10",
                            info->release_id().c_str(), version.build,
                            version.patch);
#elif BUILDFLAG(IS_LINUX)
  return base::StrCat({base::GetLinuxDistro(), ", kernel ",
                       base::SysInfo::OperatingSystemVersion()});
#else
  return base::StrCat({base::SysInfo::OperatingSystemName(), " ",
                       base::SysInfo::OperatingSystemVersion()});
#endif
}

std::string GraphicsCard() {
  const auto info = content::GpuDataManager::GetInstance()->GetGPUInfo();
  const auto& gpu = info.active_gpu();
  const auto name = Line(gpu.device_string);
  return base::StringPrintf(
      "%s (%04x:%04x), driver %s", name.empty() ? "unknown" : name.c_str(),
      gpu.vendor_id, gpu.device_id,
      gpu.driver_version.empty() ? "unknown"
                                 : Line(gpu.driver_version).c_str());
}

void AppendBlock(std::string& text,
                 std::string_view title,
                 const std::vector<std::string>& lines) {
  if (!lines.empty()) {
    base::StrAppend(&text, {"\n\n", title, "\n```\n",
                            base::JoinString(lines, "\n"), "\n```"});
  }
}

std::string_view Outcome(ProblemOutcome outcome) {
  switch (outcome) {
    case ProblemOutcome::kRecovered:
      return "Part of the interface crashed, and Krypton kept running.";
    case ProblemOutcome::kInterfaceClosed:
      return "Part of the interface crashed, and the interface closed in that "
             "window.";
    case ProblemOutcome::kBrowserClosed:
      return "The interface crashed, and Krypton closed.";
  }
}

std::string Description(const ProblemReport& report,
                        std::string_view system,
                        std::string_view graphics) {
  std::string text = base::StrCat(
      {"**What were you doing when this happened?**\n\n\n\n"
       "**What happened**\n",
       Outcome(report.outcome),
       "\n\n**Details, filled in by Krypton**\n- Problem: ", report.summary,
       "\n- Place: ", report.location,
       "\n- Interface: ", Module::Get().legacy() ? "legacy" : "current",
       "\n- Graphics: ", graphics, "\n- System: ", system,
       "\n- Chromium: ", version_info::GetVersionNumber()});
  AppendBlock(text, "Stack", report.stack);
  AppendBlock(text, "Warnings before it", report.warnings);
  return text;
}

GURL IssueUrl(const ProblemReport& report,
              std::string_view system,
              std::string_view graphics) {
  const auto description = Description(report, system, graphics);
  GURL url(kNewIssueUrl);
  url = net::AppendQueryParameter(
      url, "title",
      base::StrCat({"[Bug]: Interface crash at ", report.location}));
#if BUILDFLAG(IS_WIN)
  // The names of the form's fields.
  url = net::AppendQueryParameter(url, "template", "bug_report.yml");
  url = net::AppendQueryParameter(url, "version",
                                  version_info::GetHeliumVersionNumber());
  url = net::AppendQueryParameter(url, "windows", system);
  return net::AppendQueryParameter(url, "steps", description);
#else
  return net::AppendQueryParameter(
      url, "body",
      base::StrCat({description, "\n\nKrypton version: ",
                    version_info::GetHeliumVersionNumber()}));
#endif
}

}  // namespace

ProblemReport::ProblemReport() = default;
ProblemReport::ProblemReport(ProblemReport&&) = default;
ProblemReport& ProblemReport::operator=(ProblemReport&&) = default;
ProblemReport::~ProblemReport() = default;

std::optional<ProblemReport> CopyProblemReport(const KrProblemReport* record) {
  if (!record || record->struct_size < sizeof(KrProblemReport) ||
      !Readable(record->summary) || !Readable(record->location) ||
      !Readable(record->stack) || !Readable(record->warnings)) {
    return std::nullopt;
  }
  ProblemReport report;
  if (record->flags & KR_PROBLEM_FATAL) {
    report.outcome = ProblemOutcome::kBrowserClosed;
  } else if (record->flags & KR_PROBLEM_INTERFACE_CLOSED) {
    report.outcome = ProblemOutcome::kInterfaceClosed;
  }
  report.summary =
      Line(std::string_view(record->summary.data, record->summary.size));
  report.location =
      Line(std::string_view(record->location.data, record->location.size));
  if (report.location.empty()) {
    return std::nullopt;
  }
  report.stack = Lines(record->stack);
  if (report.stack.size() > kMaxStackLines) {
    report.stack.resize(kMaxStackLines);
  }
  report.warnings = Lines(record->warnings);
  if (report.warnings.size() > kMaxWarnings) {
    report.warnings.erase(report.warnings.begin(),
                          report.warnings.end() - kMaxWarnings);
  }
  return report;
}

GURL ProblemIssueUrl(ProblemReport report) {
  const auto system = SystemVersion();
  const auto graphics = GraphicsCard();
  // Old warnings go first, then the outer end of the stack.
  for (;;) {
    auto url = IssueUrl(report, system, graphics);
    if (url.spec().size() <= kMaxUrl) {
      return url;
    }
    if (!report.warnings.empty()) {
      report.warnings.erase(report.warnings.begin());
    } else if (!report.stack.empty()) {
      report.stack.pop_back();
    } else {
      return url;
    }
  }
}

}  // namespace krypton_ui
