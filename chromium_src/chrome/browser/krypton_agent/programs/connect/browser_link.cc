#include "chrome/browser/krypton_agent/programs/connect/browser_link.h"

#include <windows.h>

#include <array>
#include <optional>
#include <utility>

#include "base/base_paths.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/path_service.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"

namespace krypton_connect {
namespace {

constexpr int kMaxDoorBytes = 4096;
constexpr size_t kMaxMessage = 32 * 1024 * 1024;
constexpr DWORD kBusyWait = 3000;
// The browser makes no others. A name from a file has to look like one.
constexpr std::string_view kDoorPrefix = R"(\\.\pipe\krypton-programs-)";

std::string PublishedDoor() {
  base::FilePath folder;
  std::string json;
  if (!base::PathService::Get(base::DIR_EXE, &folder) ||
      !base::ReadFileToStringWithMaxSize(folder.Append(L"door.json"), &json,
                                         kMaxDoorBytes)) {
    return {};
  }
  const auto file = base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  const auto* door = file ? file->FindString("door") : nullptr;
  return door ? *door : std::string();
}

base::win::ScopedHandle OpenDoor(const std::string& door) {
  if (!door.starts_with(kDoorPrefix)) {
    return {};
  }
  const auto name = base::UTF8ToWide(door);
  const auto open = [&name] {
    // The browser may learn who calls, but not act for the program.
    return base::win::ScopedHandle(CreateFileW(
        name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION,
        nullptr));
  };
  auto pipe = open();
  if (!pipe.is_valid() && GetLastError() == ERROR_PIPE_BUSY &&
      WaitNamedPipeW(name.c_str(), kBusyWait)) {
    pipe = open();
  }
  return pipe;
}

// Waits until an operation on the pipe is through. Returns its size, or none.
std::optional<DWORD> Finish(HANDLE pipe, OVERLAPPED& operation, BOOL done) {
  DWORD bytes = 0;
  if (!done && GetLastError() != ERROR_IO_PENDING) {
    return std::nullopt;
  }
  return GetOverlappedResult(pipe, &operation, &bytes, TRUE)
             ? std::optional(bytes)
             : std::nullopt;
}

base::win::ScopedHandle NewEvent() {
  return base::win::ScopedHandle(CreateEventW(nullptr, TRUE, FALSE, nullptr));
}

}  // namespace

BrowserLink::BrowserLink(std::string door) : door_(std::move(door)) {}

BrowserLink::~BrowserLink() {
  Close();
}

void BrowserLink::Ask(std::string_view method,
                      base::DictValue params,
                      Answer answer) {
  if (!Connect()) {
    std::move(answer).Run(nullptr);
    return;
  }
  Send(method, std::move(params), std::move(answer));
}

bool BrowserLink::Connect() {
  {
    base::AutoLock lock(lock_);
    if (open_) {
      return true;
    }
  }
  Close();
  pipe_ = OpenDoor(door_.empty() ? PublishedDoor() : door_);
  if (!pipe_.is_valid()) {
    return false;
  }
  {
    base::AutoLock lock(lock_);
    open_ = true;
  }
  reader_ =
      std::make_unique<base::DelegateSimpleThread>(this, "KryptonAnswers");
  reader_->Start();
  return Send("hello", base::DictValue().Set("client", client_),
              base::DoNothing());
}

bool BrowserLink::Send(std::string_view method,
                       base::DictValue params,
                       Answer answer) {
  const auto id = base::StrCat({"s-", base::NumberToString(++last_id_)});
  const auto line = base::WriteJson(base::DictValue()
                                        .Set("v", 1)
                                        .Set("type", "request")
                                        .Set("id", id)
                                        .Set("method", method)
                                        .Set("params", std::move(params)));
  {
    base::AutoLock lock(lock_);
    if (open_ && line) {
      waiting_.emplace(id, std::move(answer));
    }
  }
  if (answer) {
    std::move(answer).Run(nullptr);
    return false;
  }
  if (!Write(base::StrCat({*line, "\n"}))) {
    // Everybody who waits hears about it from the reading thread.
    CancelIoEx(pipe_.get(), nullptr);
    return false;
  }
  return true;
}

bool BrowserLink::Write(std::string_view line) {
  const auto done = NewEvent();
  OVERLAPPED operation{};
  operation.hEvent = done.get();
  const auto written =
      Finish(pipe_.get(), operation,
             WriteFile(pipe_.get(), line.data(),
                       static_cast<DWORD>(line.size()), nullptr, &operation));
  return written == line.size();
}

void BrowserLink::Run() {
  const auto done = NewEvent();
  std::array<char, 65536> buffer;
  std::string input;
  while (true) {
    ResetEvent(done.get());
    OVERLAPPED operation{};
    operation.hEvent = done.get();
    const auto bytes = Finish(pipe_.get(), operation,
                              ReadFile(pipe_.get(), buffer.data(),
                                       buffer.size(), nullptr, &operation));
    if (!bytes || !*bytes) {
      break;
    }
    input.append(buffer.data(), *bytes);
    size_t start = 0;
    for (size_t end = input.find('\n'); end != std::string::npos;
         end = input.find('\n', start)) {
      Receive(std::string_view(input).substr(start, end - start));
      start = end + 1;
    }
    input.erase(0, start);
    if (input.size() > kMaxMessage) {
      break;
    }
  }
  std::map<std::string, Answer, std::less<>> waiting;
  {
    base::AutoLock lock(lock_);
    open_ = false;
    waiting.swap(waiting_);
  }
  for (auto& [id, answer] : waiting) {
    std::move(answer).Run(nullptr);
  }
}

void BrowserLink::Receive(std::string_view line) {
  const auto message = base::JSONReader::ReadDict(line, base::JSON_PARSE_RFC);
  const auto* id = message ? message->FindString("id") : nullptr;
  if (!id) {
    return;
  }
  Answer answer;
  {
    base::AutoLock lock(lock_);
    if (const auto found = waiting_.find(*id); found != waiting_.end()) {
      answer = std::move(found->second);
      waiting_.erase(found);
    }
  }
  if (answer) {
    std::move(answer).Run(&*message);
  }
}

void BrowserLink::Close() {
  if (!reader_) {
    return;
  }
  CancelIoEx(pipe_.get(), nullptr);
  reader_->Join();
  reader_.reset();
  pipe_.Close();
}

}  // namespace krypton_connect
