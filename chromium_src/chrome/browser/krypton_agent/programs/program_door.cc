#include "chrome/browser/krypton_agent/programs/program_door.h"

#include <windows.h>

#include <sddl.h>

#include <array>
#include <deque>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/synchronization/lock.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/unguessable_token.h"
#include "base/win/scoped_handle.h"
#include "base/win/scoped_localalloc.h"
#include "base/win/win_util.h"
#include "chrome/browser/krypton_agent/programs/program_start.h"

namespace krypton_agent {
namespace {

constexpr size_t kMaxMessage = 1024 * 1024;
constexpr size_t kMaxQueued = 64;
constexpr size_t kMaxLinks = 12;
constexpr DWORD kWriteTimeout = 10000;

base::win::ScopedHandle NewEvent() {
  return base::win::ScopedHandle(
      CreateEventW(nullptr, /*bManualReset=*/TRUE, FALSE, nullptr));
}

}  // namespace

// One connected krypton-connect, on a thread of its own.
class ProgramDoor::Link : public base::RefCountedThreadSafe<Link> {
 public:
  Link(int id, base::win::ScopedHandle pipe)
      : id_(id), pipe_(std::move(pipe)) {}

  int id() const { return id_; }
  bool valid() const {
    return stop_.is_valid() && filled_.is_valid() && read_.is_valid();
  }

  void Stop() { SetEvent(stop_.get()); }

  void Queue(const base::DictValue& message) {
    auto line = base::WriteJson(message);
    if (!line) {
      return;
    }
    line->push_back('\n');
    base::AutoLock lock(lock_);
    if (queue_.size() >= kMaxQueued) {
      Stop();  // It sends without ever reading an answer.
      return;
    }
    queue_.push_back(std::move(*line));
    SetEvent(filled_.get());
  }

  base::Process Connector() const {
    ULONG pid = 0;
    return GetNamedPipeClientProcessId(pipe_.get(), &pid)
               ? base::Process::OpenWithAccess(
                     pid, PROCESS_QUERY_LIMITED_INFORMATION)
               : base::Process();
  }

  // Reads until the program goes, the link is stopped, or a message is broken.
  void Serve(base::RepeatingCallback<void(base::DictValue)> deliver) {
    std::array<char, 16384> buffer;
    std::string input;
    while (true) {
      ResetEvent(read_.get());
      OVERLAPPED operation{};
      operation.hEvent = read_.get();
      DWORD bytes = 0;
      if (!ReadFile(pipe_.get(), buffer.data(), buffer.size(), &bytes,
                    &operation) &&
          (GetLastError() != ERROR_IO_PENDING || !Await(operation, bytes))) {
        return;
      }
      if (!bytes) {
        return;
      }
      input.append(buffer.data(), bytes);
      size_t start = 0;
      for (size_t end = input.find('\n'); end != std::string::npos;
           end = input.find('\n', start)) {
        auto message = base::JSONReader::ReadDict(
            std::string_view(input).substr(start, end - start),
            base::JSON_PARSE_RFC);
        if (!message || message->FindInt("v") != 1) {
          return;
        }
        deliver.Run(std::move(*message));
        start = end + 1;
      }
      input.erase(0, start);
      if (input.size() > kMaxMessage) {
        return;
      }
    }
  }

 private:
  friend class base::RefCountedThreadSafe<Link>;
  ~Link() = default;

  // Sends what is queued while it waits for the next message.
  bool Await(OVERLAPPED& operation, DWORD& bytes) {
    const std::array<HANDLE, 3> events{stop_.get(), read_.get(), filled_.get()};
    DWORD event = 0;
    do {
      event =
          WaitForMultipleObjects(events.size(), events.data(), FALSE, INFINITE);
    } while (event == WAIT_OBJECT_0 + 2 && SendQueued());
    if (event == WAIT_OBJECT_0 + 1) {
      return GetOverlappedResult(pipe_.get(), &operation, &bytes, FALSE);
    }
    CancelIoEx(pipe_.get(), &operation);
    GetOverlappedResult(pipe_.get(), &operation, &bytes, TRUE);
    return false;
  }

  bool SendQueued() {
    std::deque<std::string> lines;
    {
      base::AutoLock lock(lock_);
      lines.swap(queue_);
      ResetEvent(filled_.get());
    }
    for (const auto& line : lines) {
      if (!Write(line)) {
        return false;
      }
    }
    return true;
  }

  bool Write(std::string_view line) {
    const auto done = NewEvent();
    OVERLAPPED operation{};
    operation.hEvent = done.get();
    DWORD written = 0;
    if (!done.is_valid()) {
      return false;
    }
    if (!WriteFile(pipe_.get(), line.data(), static_cast<DWORD>(line.size()),
                   &written, &operation)) {
      if (GetLastError() != ERROR_IO_PENDING) {
        return false;
      }
      const std::array<HANDLE, 2> events{stop_.get(), done.get()};
      const bool finished =
          WaitForMultipleObjects(events.size(), events.data(), FALSE,
                                 kWriteTimeout) == WAIT_OBJECT_0 + 1;
      if (!finished) {
        CancelIoEx(pipe_.get(), &operation);
      }
      if (!GetOverlappedResult(pipe_.get(), &operation, &written, TRUE) ||
          !finished) {
        return false;
      }
    }
    return written == line.size();
  }

  const int id_;
  const base::win::ScopedHandle pipe_;
  const base::win::ScopedHandle stop_ = NewEvent();
  const base::win::ScopedHandle filled_ = NewEvent();
  const base::win::ScopedHandle read_ = NewEvent();
  base::Lock lock_;
  std::deque<std::string> queue_ GUARDED_BY(lock_);
};

class ProgramDoor::State : public base::RefCountedThreadSafe<State> {
 public:
  State(Host& host, base::FilePath connector, std::wstring name)
      : home_(base::SequencedTaskRunner::GetCurrentDefault()),
        connector_(std::move(connector)),
        name_(std::move(name)),
        host_(&host) {}

  bool Open() {
    const auto waiter = Thread();
    return stop_.is_valid() && waiter &&
           waiter->PostTask(FROM_HERE, base::BindOnce(&State::Accept, this));
  }

  void Stop() {
    host_ = nullptr;
    SetEvent(stop_.get());
    base::AutoLock lock(lock_);
    for (const auto& [id, link] : links_) {
      link->Stop();
    }
  }

  void Send(int id, const base::DictValue& message) {
    if (const auto link = Find(id)) {
      link->Queue(message);
    }
  }

  void Close(int id) {
    if (const auto link = Find(id)) {
      link->Stop();
    }
  }

 private:
  friend class base::RefCountedThreadSafe<State>;
  ~State() = default;

  static scoped_refptr<base::SingleThreadTaskRunner> Thread() {
    return base::ThreadPool::CreateSingleThreadTaskRunner(
        {base::MayBlock(), base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
        base::SingleThreadTaskRunnerThreadMode::DEDICATED);
  }

  scoped_refptr<Link> Find(int id) {
    base::AutoLock lock(lock_);
    const auto link = links_.find(id);
    return link == links_.end() ? nullptr : link->second;
  }

  // Waits for the next program, until the door closes.
  void Accept() {
    std::wstring user;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!base::win::GetUserSidString(&user) ||
        !ConvertStringSecurityDescriptorToSecurityDescriptorW(
            base::StrCat({L"D:P(A;;GA;;;", user, L")"}).c_str(),
            SDDL_REVISION_1, &descriptor, nullptr)) {
      LOG(ERROR) << "Krypton Agent could not protect the programs' pipe";
      return;
    }
    const base::win::ScopedLocalAlloc owned(descriptor);
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), descriptor, FALSE};
    for (DWORD first = FILE_FLAG_FIRST_PIPE_INSTANCE;; first = 0) {
      base::win::ScopedHandle pipe(CreateNamedPipeW(
          name_.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | first,
          PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_REJECT_REMOTE_CLIENTS,
          PIPE_UNLIMITED_INSTANCES, 65536, 65536, 0, &attributes));
      if (!pipe.is_valid()) {
        PLOG(ERROR) << "Krypton Agent could not open the programs' pipe";
        return;
      }
      if (!Connect(pipe.get())) {
        return;
      }
      Serve(std::move(pipe));
    }
  }

  bool Connect(HANDLE pipe) const {
    const auto connected = NewEvent();
    OVERLAPPED operation{};
    operation.hEvent = connected.get();
    if (!connected.is_valid()) {
      return false;
    }
    if (ConnectNamedPipe(pipe, &operation) ||
        GetLastError() == ERROR_PIPE_CONNECTED) {
      return WaitForSingleObject(stop_.get(), 0) != WAIT_OBJECT_0;
    }
    if (GetLastError() != ERROR_IO_PENDING) {
      // The program left again. The next one gets a pipe of its own.
      return WaitForSingleObject(stop_.get(), 50) != WAIT_OBJECT_0;
    }
    const std::array<HANDLE, 2> events{stop_.get(), connected.get()};
    if (WaitForMultipleObjects(events.size(), events.data(), FALSE, INFINITE) ==
        WAIT_OBJECT_0 + 1) {
      return true;
    }
    DWORD ignored = 0;
    CancelIoEx(pipe, &operation);
    GetOverlappedResult(pipe, &operation, &ignored, TRUE);
    return false;
  }

  void Serve(base::win::ScopedHandle pipe) {
    auto link = base::MakeRefCounted<Link>(++last_link_, std::move(pipe));
    const auto thread = Thread();
    {
      base::AutoLock lock(lock_);
      if (!link->valid() || !thread || links_.size() >= kMaxLinks) {
        return;
      }
      links_.emplace(link->id(), link);
    }
    thread->PostTask(FROM_HERE,
                     base::BindOnce(&State::Run, this, std::move(link)));
  }

  void Run(scoped_refptr<Link> link) {
    const int id = link->id();
    const auto connector = link->Connector();
    if (base::FilePath::CompareEqualIgnoreCase(ImageOf(connector).value(),
                                               connector_.value())) {
      if (auto caller = IdentifyCaller(connector)) {
        LOG(INFO) << "Krypton Agent connected the program "
                  << caller->path.BaseName();
        Report(base::BindOnce(
            &State::Arrived, this,
            Arrival{id, std::move(*caller), FindStartedTask(connector)}));
        link->Serve(base::BindRepeating(
            [](scoped_refptr<State> self, int id, base::DictValue message) {
              self->Report(base::BindOnce(&State::Received, self, id,
                                          std::move(message)));
            },
            base::WrapRefCounted(this), id));
        Report(base::BindOnce(&State::Left, this, id));
      }
    } else {
      LOG(WARNING) << "Krypton Agent turned away a program at its pipe";
    }
    base::AutoLock lock(lock_);
    links_.erase(id);
  }

  void Report(base::OnceClosure step) {
    home_->PostTask(FROM_HERE, std::move(step));
  }

  void Arrived(Arrival arrival) {
    if (host_) {
      host_->OnProgramArrived(std::move(arrival));
    }
  }

  void Received(int id, base::DictValue message) {
    if (host_) {
      host_->OnProgramMessage(id, std::move(message));
    }
  }

  void Left(int id) {
    if (host_) {
      host_->OnProgramLeft(id);
    }
  }

  const scoped_refptr<base::SequencedTaskRunner> home_;
  const base::FilePath connector_;
  const std::wstring name_;
  const base::win::ScopedHandle stop_ = NewEvent();
  raw_ptr<Host> host_;  // Only on `home_`. Null once the door closes.
  int last_link_ = 0;   // Only on the thread that waits for programs.
  base::Lock lock_;
  std::map<int, scoped_refptr<Link>> links_ GUARDED_BY(lock_);
};

ProgramDoor::ProgramDoor(Host& host, base::FilePath connector)
    : name_(base::StrCat({R"(\\.\pipe\krypton-programs-)",
                          base::UnguessableToken::Create().ToString()})),
      state_(base::MakeRefCounted<State>(host,
                                         std::move(connector),
                                         base::UTF8ToWide(name_))) {
  if (!state_->Open()) {
    LOG(ERROR) << "Krypton Agent could not wait for programs";
  }
}

ProgramDoor::~ProgramDoor() {
  state_->Stop();
}

void ProgramDoor::Send(int link, base::DictValue message) {
  state_->Send(link, message);
}

void ProgramDoor::Close(int link) {
  state_->Close(link);
}

}  // namespace krypton_agent
