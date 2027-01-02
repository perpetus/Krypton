// krypton-connect: the user's own agent programs run it to get the browser's
// tools. It talks to the program over its standard input and output, and to the
// browser over a pipe that only the same user can open. It decides nothing: who
// may do what is the browser's business.

#include <windows.h>

#include <array>
#include <string>
#include <string_view>

#include "base/at_exit.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/synchronization/lock.h"
#include "chrome/browser/krypton_agent/programs/connect/browser_link.h"
#include "chrome/browser/krypton_agent/programs/connect/tool_server.h"

namespace {

constexpr size_t kMaxMessage = 8 * 1024 * 1024;
constexpr std::string_view kUsage =
    "krypton-connect gives an AI program on this computer the tools of the "
    "Krypton browser.\nAdd it to the program's MCP servers as a command with "
    "the argument mcp, or use Krypton's Settings > AI > Programs on this "
    "computer.\n";

bool WriteAll(HANDLE out, std::string_view text) {
  while (!text.empty()) {
    DWORD written = 0;
    if (!WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &written,
                   nullptr)) {
      return false;
    }
    text.remove_prefix(written);
  }
  return true;
}

int Serve(std::string door) {
  const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
  const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
  base::Lock writing;
  krypton_connect::BrowserLink link(std::move(door));
  krypton_connect::ToolServer server(
      link,
      base::BindRepeating(
          [](base::Lock* writing, HANDLE out, const base::DictValue& message) {
            auto line = base::WriteJson(message);
            if (!line) {
              return;
            }
            line->push_back('\n');
            base::AutoLock lock(*writing);
            WriteAll(out, *line);
          },
          base::Unretained(&writing), out));
  std::array<char, 65536> buffer;
  std::string input;
  DWORD bytes = 0;
  while (ReadFile(in, buffer.data(), buffer.size(), &bytes, nullptr) && bytes) {
    input.append(buffer.data(), bytes);
    size_t start = 0;
    for (size_t end = input.find('\n'); end != std::string::npos;
         end = input.find('\n', start)) {
      if (auto message = base::JSONReader::ReadDict(
              std::string_view(input).substr(start, end - start),
              base::JSON_PARSE_RFC)) {
        server.Receive(std::move(*message));
      }
      start = end + 1;
    }
    input.erase(0, start);
    if (input.size() > kMaxMessage) {
      break;
    }
  }
  // Its answers still use the server.
  link.Close();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  base::AtExitManager at_exit;
  base::CommandLine::Init(argc, argv);
  // The output belongs to the protocol, and nothing of it is written down.
  logging::SetMinLogLevel(logging::LOGGING_FATAL);
  const auto& line = *base::CommandLine::ForCurrentProcess();
  const auto arguments = line.GetArgs();
  if (arguments.size() != 1 || arguments[0] != L"mcp") {
    WriteAll(GetStdHandle(STD_ERROR_HANDLE), kUsage);
    return 2;
  }
  return Serve(line.GetSwitchValueUTF8("door"));
}
