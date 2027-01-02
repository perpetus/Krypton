#include "chrome/browser/krypton_agent/programs/program_start.h"

#include <windows.h>

#include <algorithm>
#include <map>
#include <optional>
#include <vector>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/environment.h"
#include "base/files/file_util.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/synchronization/lock.h"
#include "base/values.h"
#include "base/win/scoped_handle.h"
#include "chrome/browser/krypton_agent/programs/program_identity.h"
#include "chrome/common/chrome_paths.h"

namespace krypton_agent {
namespace {

// What the program reads first. The user's own words follow from the tool.
constexpr wchar_t kFirstWords[] =
    L"I'm handing you a task from Krypton, my browser. Call the tool get_task "
    L"of the krypton server to read it, then do it. Use the other krypton "
    L"tools for everything on web pages.";

// The programs that the browser started, by the number of their task. All that
// a program starts belongs to the same job.
class StartedTasks {
 public:
  static StartedTasks& Get() {
    static base::NoDestructor<StartedTasks> tasks;
    return *tasks;
  }

  int Add(base::win::ScopedHandle job) {
    base::AutoLock lock(lock_);
    jobs_.emplace(++last_, std::move(job));
    return last_;
  }

  int Find(HANDLE process) {
    base::AutoLock lock(lock_);
    for (const auto& [task, job] : jobs_) {
      BOOL member = FALSE;
      if (IsProcessInJob(process, job.get(), &member) && member) {
        return task;
      }
    }
    return 0;
  }

  bool IsRunning(int task) {
    base::AutoLock lock(lock_);
    const auto job = jobs_.find(task);
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION counts{};
    return job != jobs_.end() &&
           QueryInformationJobObject(job->second.get(),
                                     JobObjectBasicAccountingInformation,
                                     &counts, sizeof(counts), nullptr) &&
           counts.ActiveProcesses > 0;
  }

  void Remove(int task) {
    base::AutoLock lock(lock_);
    jobs_.erase(task);
  }

 private:
  base::Lock lock_;
  std::map<int, base::win::ScopedHandle> jobs_ GUARDED_BY(lock_);
  int last_ GUARDED_BY(lock_) = 0;
};

base::ListValue ConnectorArguments(const ProgramStart& start) {
  return base::ListValue().Append("mcp").Append(
      base::StrCat({"--door=", start.door}));
}

// A string in TOML that takes everything literally.
std::optional<std::wstring> TomlLiteral(std::string_view text) {
  if (text.contains('\'') || text.contains('\n')) {
    return std::nullopt;
  }
  return base::StrCat({L"'", base::UTF8ToWide(text), L"'"});
}

struct Invocation {
  std::vector<std::wstring> arguments;
  base::EnvironmentMap environment;
};

// Claude Code takes the servers of one session from a file.
std::optional<Invocation> ForClaude(const ProgramStart& start) {
  const auto config = base::DictValue().Set(
      "mcpServers",
      base::DictValue().Set("krypton",
                            base::DictValue()
                                .Set("type", "stdio")
                                .Set("command", start.connector.AsUTF8Unsafe())
                                .Set("args", ConnectorArguments(start))));
  const auto file = start.connector.DirName().Append(L"claude-task.json");
  const auto json = base::WriteJson(config);
  if (!json || !base::WriteFile(file, *json)) {
    return std::nullopt;
  }
  // The option takes any number of files, so it has to come last.
  return Invocation{.arguments = {kFirstWords, L"--mcp-config", file.value()}};
}

std::optional<Invocation> ForCodex(const ProgramStart& start) {
  const auto command = TomlLiteral(start.connector.AsUTF8Unsafe());
  const auto door = TomlLiteral(base::StrCat({"--door=", start.door}));
  if (!command || !door) {
    return std::nullopt;
  }
  return Invocation{
      .arguments = {
          L"-c", base::StrCat({L"mcp_servers.krypton.command=", *command}),
          L"-c",
          base::StrCat({L"mcp_servers.krypton.args=['mcp',", *door, L"]"}),
          // A question to the user can wait for a while.
          L"-c", L"mcp_servers.krypton.tool_timeout_sec=600", kFirstWords}};
}

std::optional<Invocation> ForOpenCode(const ProgramStart& start) {
  auto command = base::ListValue().Append(start.connector.AsUTF8Unsafe());
  for (auto& argument : ConnectorArguments(start)) {
    command.Append(std::move(argument));
  }
  const auto config = base::WriteJson(base::DictValue().Set(
      "mcp", base::DictValue().Set("krypton",
                                   base::DictValue()
                                       .Set("type", "local")
                                       .Set("enabled", true)
                                       .Set("timeout", 600000)
                                       .Set("command", std::move(command)))));
  if (!config) {
    return std::nullopt;
  }
  // Without a server of its own, its tools would run in a service that other
  // sessions share.
  return Invocation{
      .arguments = {L"--standalone", L"--prompt", kFirstWords},
      .environment = {{L"OPENCODE_CONFIG_CONTENT", base::UTF8ToWide(*config)}}};
}

std::optional<Invocation> InvocationFor(const ProgramStart& start) {
  const auto& driver = start.program.driver;
  return driver == "claude"     ? ForClaude(start)
         : driver == "codex"    ? ForCodex(start)
         : driver == "opencode" ? ForOpenCode(start)
                                : std::nullopt;
}

base::win::ScopedHandle NewJob() {
  base::win::ScopedHandle job(CreateJobObjectW(nullptr, nullptr));
  // The job only tells which programs belong to the task. It ends none of them,
  // and lets them start others outside of it, such as an update.
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_BREAKAWAY_OK;
  return job.is_valid() && SetInformationJobObject(
                               job.get(), JobObjectExtendedLimitInformation,
                               &limits, sizeof(limits))
             ? std::move(job)
             : base::win::ScopedHandle();
}

// A program in the folder where it works could be anybody's.
bool IsSafeToStart(const ProgramStart& start) {
  const auto& program = start.program.executable;
  return program.IsAbsolute() && !program.ReferencesParent() &&
         program.MatchesExtension(L".exe") && base::PathExists(program) &&
         start.folder.IsAbsolute() && !start.folder.IsParent(program) &&
         !start.folder.IsParent(start.program.script) &&
         base::PathExists(start.connector);
}

}  // namespace

bool CanStartProgram(std::string_view driver) {
  return driver == "claude" || driver == "codex" || driver == "opencode";
}

base::FilePath DefaultWorkFolder() {
  base::FilePath documents;
  return base::PathService::Get(chrome::DIR_USER_DOCUMENTS, &documents)
             ? documents.Append(L"Krypton")
             : base::FilePath();
}

int StartProgramForTask(const ProgramStart& start) {
  auto invocation = InvocationFor(start);
  auto job = NewJob();
  if (!invocation || !job.is_valid() || !IsSafeToStart(start) ||
      !base::CreateDirectory(start.folder)) {
    LOG(WARNING) << "Krypton Agent can't start a program for a task";
    return 0;
  }
  base::CommandLine line(start.program.executable);
  if (!start.program.script.empty()) {
    line.AppendArgPath(start.program.script);
  }
  // Each argument counts as it is, also one that looks like a switch.
  std::wstring command = line.GetCommandLineString();
  for (const auto& argument : invocation->arguments) {
    base::StrAppend(
        &command,
        {L" ", base::CommandLine::QuoteForCommandLineToArgvW(argument)});
  }
  base::LaunchOptions options;
  options.current_directory = start.folder;
  options.environment = std::move(invocation->environment);
  options.job_handle = job.get();
  options.grant_foreground_privilege = true;
  // Its job is known before its first instruction runs.
  const int task = StartedTasks::Get().Add(std::move(job));
  if (!base::LaunchProcess(command, options).IsValid()) {
    PLOG(WARNING) << "Krypton Agent could not start a program for a task";
    ForgetStartedTask(task);
    return 0;
  }
  return task;
}

int FindStartedTask(const base::Process& process) {
  return process.IsValid() ? StartedTasks::Get().Find(process.Handle()) : 0;
}

bool IsTaskRunning(int task) {
  return StartedTasks::Get().IsRunning(task);
}

void ForgetStartedTask(int task) {
  StartedTasks::Get().Remove(task);
}

}  // namespace krypton_agent
