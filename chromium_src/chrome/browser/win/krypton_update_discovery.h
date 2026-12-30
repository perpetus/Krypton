// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_DISCOVERY_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_DISCOVERY_H_

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/version.h"
#include "chrome/browser/win/krypton_update_verdict.h"

class GURL;

namespace net {
struct RedirectInfo;
}

namespace network {
class SimpleURLLoader;
namespace mojom {
class URLResponseHead;
}
}  // namespace network

namespace krypton {

// Asks for the small signed file that names the newest version: Krypton's own
// server first, and GitHub only when that server has no usable answer. One
// short request, whose connection is closed as soon as the answer is there.
// Lives on the UI thread; signatures are checked off it.
class UpdateDiscovery {
 public:
  enum class Outcome {
    kCurrent,
    kNewer,
    // Every server was asked and none had a usable answer.
    kFailed,
    // Every server asked the browser to wait, so none was asked.
    kWaiting,
  };
  struct Found {
    Outcome outcome = Outcome::kFailed;
    base::Version version;
    // The usable file. Empty when only an older version was announced.
    std::string envelope;
    // What Krypton's server calls this file, for asking whether it changed.
    std::string etag;
    // When a server that asked the browser to wait may be asked again.
    base::Time earliest_retry;
    // True when a server answered at all, so the connection itself works.
    bool reached_server = false;
  };
  using Callback = base::OnceCallback<void(Found)>;

  UpdateDiscovery();
  UpdateDiscovery(const UpdateDiscovery&) = delete;
  UpdateDiscovery& operator=(const UpdateDiscovery&) = delete;
  ~UpdateDiscovery();

  // `accepted` is the newest file accepted before and `etag` its name on
  // Krypton's server; both may be empty. A check the user asked for goes past
  // every cache.
  void Start(bool asked_by_user,
             std::string accepted,
             std::string etag,
             Callback done);
  // Stops without running the callback.
  void Cancel();
  bool running() const { return !done_.is_null(); }

 private:
  static constexpr size_t kServers = 2;

  void AskNext();
  void Ask(bool only_if_changed);
  void OnRedirect(const GURL& from,
                  const net::RedirectInfo& redirect,
                  const network::mojom::URLResponseHead& response,
                  std::vector<std::string>* removed_headers);
  void OnAnswered(bool only_if_changed, std::optional<std::string> body);
  void Judge(std::string envelope, std::string etag, bool unchanged);
  void OnJudged(std::string envelope,
                std::string etag,
                bool unchanged,
                UpdateVerdict verdict);
  void Finish(Found found);

  bool asked_by_user_ = false;
  std::string accepted_;
  std::string accepted_etag_;
  Callback done_;

  // The server being asked, and what the attempt has learned so far.
  size_t server_ = 0;
  bool asked_any_ = false;
  bool saw_older_ = false;
  bool reached_server_ = false;
  int redirects_ = 0;
  base::TimeTicks deadline_;
  std::unique_ptr<network::SimpleURLLoader> loader_;

  // Kept between checks: when each server may be asked again.
  std::array<base::Time, kServers> ask_after_;

  SEQUENCE_CHECKER(sequence_);
  base::WeakPtrFactory<UpdateDiscovery> weak_{this};
};

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_DISCOVERY_H_
