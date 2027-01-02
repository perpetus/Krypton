#include "chrome/browser/krypton_agent/programs/program_setup.h"

#include <utility>
#include <vector>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/unguessable_token.h"
#include "base/values.h"

namespace krypton_agent {
namespace {

constexpr wchar_t kConnector[] = L"krypton-connect.exe";
constexpr wchar_t kDoorFile[] = L"door.json";
constexpr wchar_t kToolsFile[] = L"tools.json";
constexpr int kMaxDoorBytes = 4096;
constexpr base::TimeDelta kChangeLimit = base::Seconds(40);

// The copy that came with this browser.
base::FilePath ShippedConnector() {
  for (const int key : {base::DIR_MODULE, base::DIR_EXE}) {
    base::FilePath folder;
    if (base::PathService::Get(key, &folder) &&
        base::PathExists(folder.Append(kConnector))) {
      return folder.Append(kConnector);
    }
  }
  return {};
}

// A program that runs can't be replaced, but it can get another name. The old
// one goes once nothing uses it.
bool ReplaceProgram(const base::FilePath& from, const base::FilePath& to) {
  base::FileEnumerator old(to.DirName(), /*recursive=*/false,
                           base::FileEnumerator::FILES, L"*.old");
  for (auto path = old.Next(); !path.empty(); path = old.Next()) {
    base::DeleteFile(path);
  }
  if (base::ContentsEqual(from, to)) {
    return true;
  }
  if (base::PathExists(to) &&
      !base::Move(
          to,
          to.AddExtension(base::StrCat(
              {L".",
               base::UTF8ToWide(base::UnguessableToken::Create().ToString()),
               L".old"})))) {
    return false;
  }
  return base::CopyFile(from, to);
}

bool Run(const ProviderProgram& program, std::vector<std::wstring> arguments) {
  base::CommandLine line(program.executable);
  if (!program.script.empty()) {
    line.AppendArgPath(program.script);
  }
  std::wstring command = line.GetCommandLineString();
  for (const auto& argument : arguments) {
    base::StrAppend(
        &command,
        {L" ", base::CommandLine::QuoteForCommandLineToArgvW(argument)});
  }
  base::LaunchOptions options;
  options.start_hidden = true;
  const auto process = base::LaunchProcess(command, options);
  int code = -1;
  if (!process.IsValid() ||
      !process.WaitForExitWithTimeout(kChangeLimit, &code)) {
    if (process.IsValid()) {
      process.Terminate(/*exit_code=*/1, /*wait=*/false);
    }
    return false;
  }
  return code == 0;
}

// The words before the name of the server, which differ between programs.
std::vector<std::wstring> ChangeCommand(std::string_view driver, bool add) {
  std::vector<std::wstring> words{L"mcp", add ? L"add" : L"remove"};
  if (driver == "claude") {
    // In every folder, not only in the one where this runs.
    words.insert(words.end(), {L"--scope", L"user"});
  }
  words.push_back(L"krypton");
  return words;
}

}  // namespace

base::FilePath InstallConnector(const std::string& tools) {
  base::FilePath local;
  const auto shipped = ShippedConnector();
  if (shipped.empty() || !GetLocalAppData(&local) ||
      !PrepareAgentPrivateDirectories(local)) {
    LOG(ERROR) << "Krypton Agent has no connector for other programs";
    return {};
  }
  const auto folder =
      local.Append(L"Krypton").Append(L"Agent").Append(L"programs");
  const auto connector = folder.Append(kConnector);
  if (!base::CreateDirectory(folder) || !ReplaceProgram(shipped, connector)) {
    LOG(ERROR) << "Krypton Agent could not install its connector";
    return {};
  }
  base::ImportantFileWriter::WriteFileAtomically(folder.Append(kToolsFile),
                                                 tools);
  return connector;
}

bool PublishDoor(const base::FilePath& connector, std::string_view door) {
  const auto json = base::WriteJson(base::DictValue().Set("door", door));
  return json && base::ImportantFileWriter::WriteFileAtomically(
                     connector.DirName().Append(kDoorFile), *json);
}

void RetractDoor(const base::FilePath& connector, std::string_view door) {
  const auto file = connector.DirName().Append(kDoorFile);
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(file, &json, kMaxDoorBytes)) {
    return;
  }
  const auto published = base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  const auto* current = published ? published->FindString("door") : nullptr;
  // Another browser can have opened in the meantime.
  if (current && *current == door) {
    base::DeleteFile(file);
  }
}

bool CanChangeTools(std::string_view driver) {
  return driver == "claude" || driver == "codex" || driver == "antigravity";
}

bool ChangeTools(const ProviderProgram& program,
                 const base::FilePath& connector,
                 bool add) {
  if (!CanChangeTools(program.driver) || connector.empty()) {
    return false;
  }
  // Adding a name twice is an error for some of them.
  const bool removed = Run(program, ChangeCommand(program.driver, false));
  if (!add) {
    return removed;
  }
  auto command = ChangeCommand(program.driver, true);
  if (program.driver != "antigravity") {
    command.push_back(L"--");
  }
  command.insert(command.end(), {connector.value(), L"mcp"});
  return Run(program, std::move(command));
}

std::string ToolsForSettings(const base::FilePath& connector) {
  return base::WriteJsonWithOptions(
             base::DictValue().Set(
                 "mcpServers",
                 base::DictValue().Set(
                     "krypton",
                     base::DictValue()
                         .Set("command", connector.AsUTF8Unsafe())
                         .Set("args", base::ListValue().Append("mcp")))),
             base::JsonOptions::OPTIONS_PRETTY_PRINT)
      .value_or("");
}

}  // namespace krypton_agent
