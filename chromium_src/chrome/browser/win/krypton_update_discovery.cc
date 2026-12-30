// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_discovery.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/notreached.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/net/system_network_context_manager.h"
#include "chrome/browser/win/krypton_update_head.h"
#include "chrome/browser/win/krypton_update_schedule.h"
#include "net/base/load_flags.h"
#include "net/base/request_priority.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_response_headers.h"
#include "net/http/http_status_code.h"
#include "net/http/http_util.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom.h"
#include "services/network/public/mojom/network_context.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"

namespace krypton {
namespace {

// Krypton's server comes first. It gets four seconds from the name lookup to
// the last byte, so a server that is down barely delays the answer.
constexpr size_t kOwnServer = 0;
constexpr base::TimeDelta kOwnServerTime = base::Seconds(4);
constexpr base::TimeDelta kGitHubTime = base::Seconds(30);
constexpr int kMostRedirects = 5;
constexpr size_t kLongestEtag = 1024;

constexpr net::NetworkTrafficAnnotationTag kAnnotation =
    net::DefineNetworkTrafficAnnotation("krypton_update_head", R"(
      semantics {
        sender: "Krypton Updates"
        description:
          "Downloads a small signed file that names the newest version of "
          "Krypton, so the updater runs only when there is one."
        trigger:
          "Some minutes after the browser starts, then about every six hours, "
          "and when the user checks for updates on the About page."
        data: "Nothing about the user. No cookies."
        destination: OTHER
        destination_other:
          "Krypton's download server, or GitHub when that server can't answer."
      }
      policy {
        cookies_allowed: NO
        setting:
          "Allow automatic browser updates, in Privacy and security, stops the "
          "automatic checks."
        policy_exception_justification: "Not implemented."
      })");

GURL HeadUrl(size_t server) {
  return server == kOwnServer
             ? GURL(base::StrCat({"https://dl.krypton.run/windows/",
                                  kUpdateProcessor, "/stable/head"}))
             : GURL(base::StrCat(
                   {"https://github.com/perpetus/krypton-windows/releases/"
                    "latest/download/KryptonUpdate-head-win-",
                    kUpdateProcessor, ".bin"}));
}

bool IsGitHub(const GURL& url) {
  return url.SchemeIs("https") &&
         (url.host() == "github.com" ||
          url.host().ends_with(".githubusercontent.com"));
}

// When the server allows the next request, or null when it didn't say.
base::Time RetryAfter(const net::HttpResponseHeaders& headers, base::Time now) {
  const std::optional<std::string> value =
      headers.GetNormalizedHeader("Retry-After");
  base::TimeDelta wait;
  if (!value || !net::HttpUtil::ParseRetryAfterHeader(*value, now, &wait)) {
    return {};
  }
  return now + std::min(wait, UpdateSchedule::kLongestRetryAfter);
}

std::string UsableEtag(const net::HttpResponseHeaders& headers) {
  std::string etag = headers.GetNormalizedHeader("ETag").value_or("");
  if (etag.size() > kLongestEtag ||
      !std::ranges::all_of(etag, base::IsAsciiPrintable<char>)) {
    return {};
  }
  return etag;
}

}  // namespace

UpdateDiscovery::UpdateDiscovery() = default;
UpdateDiscovery::~UpdateDiscovery() = default;

void UpdateDiscovery::Start(bool asked_by_user,
                            std::string accepted,
                            std::string etag,
                            Callback done) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_);
  Cancel();
  asked_by_user_ = asked_by_user;
  accepted_ = std::move(accepted);
  accepted_etag_ = std::move(etag);
  done_ = std::move(done);
  server_ = 0;
  asked_any_ = false;
  saw_older_ = false;
  reached_server_ = false;
  AskNext();
}

void UpdateDiscovery::Cancel() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_);
  weak_.InvalidateWeakPtrs();
  loader_.reset();
  done_.Reset();
}

void UpdateDiscovery::AskNext() {
  const base::Time now = base::Time::Now();
  for (; server_ < kServers; ++server_) {
    // A wait longer than any that is granted means the clock was set back.
    const base::Time ask_after = ask_after_[server_];
    if (ask_after <= now ||
        ask_after > now + UpdateSchedule::kLongestRetryAfter) {
      break;
    }
  }
  if (server_ < kServers) {
    asked_any_ = true;
    deadline_ = base::TimeTicks::Now() +
                (server_ == kOwnServer ? kOwnServerTime : kGitHubTime);
    Ask(server_ == kOwnServer && !asked_by_user_ && !accepted_.empty() &&
        !accepted_etag_.empty());
    return;
  }

  Found found;
  if (saw_older_) {
    // The newest published version is older than this one, so nothing is newer.
    found.outcome = Outcome::kCurrent;
  } else if (asked_any_) {
    found.outcome = Outcome::kFailed;
    found.earliest_retry = std::ranges::max(ask_after_);
    found.reached_server = reached_server_;
  } else {
    found.outcome = Outcome::kWaiting;
    found.earliest_retry = std::ranges::min(ask_after_);
  }
  Finish(std::move(found));
}

void UpdateDiscovery::Ask(bool only_if_changed) {
  auto* network = g_browser_process->system_network_context_manager();
  const base::TimeDelta time_left = deadline_ - base::TimeTicks::Now();
  if (!network || !time_left.is_positive()) {
    ++server_;
    AskNext();
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = HeadUrl(server_);
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_DISABLE_CACHE;
  request->priority = asked_by_user_ ? net::MEDIUM : net::IDLE;
  request->headers.SetHeader(net::HttpRequestHeaders::kAccept,
                             "application/octet-stream");
  request->headers.SetHeader(net::HttpRequestHeaders::kAcceptEncoding,
                             "identity");
  // Nothing else is asked on this connection.
  request->headers.SetHeader(net::HttpRequestHeaders::kConnection, "close");
  if (only_if_changed) {
    request->headers.SetHeader(net::HttpRequestHeaders::kIfNoneMatch,
                               accepted_etag_);
  } else {
    request->headers.SetHeader(net::HttpRequestHeaders::kCacheControl,
                               "no-cache");
  }

  redirects_ = 0;
  loader_ = network::SimpleURLLoader::Create(std::move(request), kAnnotation);
  loader_->SetTimeoutDuration(time_left);
  loader_->SetOnRedirectCallback(
      base::BindRepeating(&UpdateDiscovery::OnRedirect, weak_.GetWeakPtr()));
  loader_->DownloadToString(network->GetSharedURLLoaderFactory().get(),
                            base::BindOnce(&UpdateDiscovery::OnAnswered,
                                           weak_.GetWeakPtr(), only_if_changed),
                            kUpdateHeadMaxBytes);
}

void UpdateDiscovery::OnRedirect(const GURL&,
                                 const net::RedirectInfo& redirect,
                                 const network::mojom::URLResponseHead&,
                                 std::vector<std::string>*) {
  // Krypton's server answers itself; GitHub sends its files from other hosts of
  // its own.
  if (server_ != kOwnServer && IsGitHub(redirect.new_url) &&
      ++redirects_ <= kMostRedirects) {
    return;
  }
  loader_.reset();
  ++server_;
  AskNext();
}

void UpdateDiscovery::OnAnswered(bool only_if_changed,
                                 std::optional<std::string> body) {
  const std::unique_ptr<network::SimpleURLLoader> loader = std::move(loader_);
  const auto* response = loader->ResponseInfo();
  const net::HttpResponseHeaders* headers =
      response ? response->headers.get() : nullptr;
  if (headers) {
    reached_server_ = true;
    const base::Time now = base::Time::Now();
    ask_after_[server_] = headers->response_code() == net::HTTP_OK
                              ? base::Time()
                              : RetryAfter(*headers, now);
    if (only_if_changed && headers->response_code() == net::HTTP_NOT_MODIFIED) {
      // The file accepted earlier may have run out since.
      Judge(accepted_, accepted_etag_, /*unchanged=*/true);
      return;
    }
    if (body && headers->response_code() == net::HTTP_OK) {
      Judge(std::move(*body),
            server_ == kOwnServer ? UsableEtag(*headers) : std::string(),
            /*unchanged=*/false);
      return;
    }
  }
  ++server_;
  AskNext();
}

void UpdateDiscovery::Judge(std::string envelope,
                            std::string etag,
                            bool unchanged) {
  auto judge = base::BindOnce(&JudgeUpdateHead, envelope, accepted_);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(),
       asked_by_user_ ? base::TaskPriority::USER_VISIBLE
                      : base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      std::move(judge),
      base::BindOnce(&UpdateDiscovery::OnJudged, weak_.GetWeakPtr(),
                     std::move(envelope), std::move(etag), unchanged));
}

void UpdateDiscovery::OnJudged(std::string envelope,
                               std::string etag,
                               bool unchanged,
                               UpdateVerdict verdict) {
  switch (verdict.kind) {
    case UpdateVerdict::Kind::kCurrent:
    case UpdateVerdict::Kind::kNewer:
      Finish({.outcome = verdict.kind == UpdateVerdict::Kind::kCurrent
                             ? Outcome::kCurrent
                             : Outcome::kNewer,
              .version = std::move(verdict.version),
              .envelope = std::move(envelope),
              .etag = std::move(etag)});
      return;
    case UpdateVerdict::Kind::kOlder:
      saw_older_ = true;
      break;
    case UpdateVerdict::Kind::kUnusable:
      if (unchanged) {
        // Ask once more for the file itself, within the same four seconds.
        Ask(/*only_if_changed=*/false);
        return;
      }
      break;
  }
  ++server_;
  AskNext();
}

void UpdateDiscovery::Finish(Found found) {
  if (asked_any_) {
    if (auto* network = g_browser_process->system_network_context_manager()) {
      // A newer kind of connection would stay open for minutes otherwise.
      network->GetContext()->CloseIdleConnections(base::DoNothing());
    }
  }
  std::move(done_).Run(std::move(found));
}

}  // namespace krypton
