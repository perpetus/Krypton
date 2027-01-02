#ifndef CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_CONNECT_BROWSER_LINK_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_CONNECT_BROWSER_LINK_H_

#include <map>
#include <memory>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/synchronization/lock.h"
#include "base/threading/simple_thread.h"
#include "base/values.h"
#include "base/win/scoped_handle.h"

namespace krypton_connect {

// The pipe to the browser. It opens with the first question, so a program can
// start before the browser does, and go on after the browser started again.
class BrowserLink final : public base::DelegateSimpleThread::Delegate {
 public:
  // The browser's message, or none when the browser isn't there.
  using Answer = base::OnceCallback<void(const base::DictValue*)>;

  // `door` is the pipe's name. Without one it is the browser that opened last.
  explicit BrowserLink(std::string door);
  ~BrowserLink() override;

  BrowserLink(const BrowserLink&) = delete;
  BrowserLink& operator=(const BrowserLink&) = delete;

  // What the program calls itself.
  void SetClient(std::string name) { client_ = std::move(name); }

  // Only on one thread. `answer` runs on another one, or right away.
  void Ask(std::string_view method, base::DictValue params, Answer answer);

  // Answers everybody who still waits, and lets go of the browser.
  void Close();

 private:
  // base::DelegateSimpleThread::Delegate:
  void Run() override;

  bool Connect();
  bool Send(std::string_view method, base::DictValue params, Answer answer);
  bool Write(std::string_view line);
  void Receive(std::string_view line);

  const std::string door_;
  std::string client_;
  base::win::ScopedHandle pipe_;
  std::unique_ptr<base::DelegateSimpleThread> reader_;
  int last_id_ = 0;
  base::Lock lock_;
  bool open_ GUARDED_BY(lock_) = false;
  std::map<std::string, Answer, std::less<>> waiting_ GUARDED_BY(lock_);
};

}  // namespace krypton_connect

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PROGRAMS_CONNECT_BROWSER_LINK_H_
