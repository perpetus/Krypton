#include "chrome/browser/krypton_agent/chat/render_libraries.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/no_destructor.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "chrome/browser/krypton_agent/isolated_network.h"
#include "net/base/isolation_info.h"
#include "net/cookies/site_for_cookies.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "third_party/re2/src/re2/re2.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace krypton_agent {
namespace {

constexpr size_t kMaxFileBytes = 6 * 1024 * 1024;
constexpr size_t kMaxFiles = 128;
constexpr size_t kMaxPathBytes = 256;
// More files than this aren't a library that a drawing needs.
constexpr int kMaxFilesPerPackage = 64;
constexpr size_t kMaxPackages = 512;

struct Host {
  // The library's place in the drawings' own origin.
  std::string_view path;
  std::string_view address;
};
// Modules of the first host name each other by "/npm/", without the host.
constexpr Host kHosts[] = {
    {"npm/", "https://cdn.jsdelivr.net/npm/"},
    {"cdnjs/", "https://cdnjs.cloudflare.com/ajax/libs/"},
    {"unpkg/", "https://unpkg.com/"},
};

constexpr auto kTraffic =
    net::DefineNetworkTrafficAnnotation("krypton_agent_render_library",
                                        R"(
      semantics {
        sender: "Krypton answer drawing"
        description: "Retrieves a public JavaScript or CSS library that a "
                     "drawing in an answer of the user's opted-in browser "
                     "agent uses."
        trigger: "The agent shows a drawing that names the library."
        data: "The public address of a file of the library. No cookies, "
              "referrer, or credentials."
        destination: OTHER
        destination_other: "jsDelivr, cdnjs or unpkg"
      }
      policy {
        cookies_allowed: NO
        setting: "Turn off visual answers in Krypton settings."
        policy_exception_justification: "Not implemented."
      })");

// A version of a package, such as npm/@scope/name@1.2.3, npm/name@4 or
// cdnjs/name/1.2.3.
const RE2& PackagePattern() {
  static const base::NoDestructor<RE2> pattern(
      "((?:npm|unpkg)/(?:@[a-z0-9][a-z0-9._-]*/)?[a-z0-9][a-z0-9._-]*"
      "@[0-9]+(?:\\.[0-9]+){0,2}(?:-[0-9A-Za-z.-]+)?"
      "|cdnjs/[A-Za-z0-9][A-Za-z0-9._-]*/[0-9][0-9A-Za-z.-]*)");
  return *pattern;
}

const Host* FindHost(std::string_view path) {
  for (const auto& host : kHosts) {
    if (path.starts_with(host.path)) {
      return &host;
    }
  }
  return nullptr;
}

// The package that `path` belongs to, or nothing for an address that isn't
// plainly a file of one.
std::string PackageOf(std::string_view path) {
  std::string package;
  std::string_view rest = path;
  if (path.size() > kMaxPathBytes ||
      !RE2::Consume(&rest, PackagePattern(), &package) ||
      (!rest.empty() && !rest.starts_with("/")) ||
      !base::ContainsOnlyChars(rest,
                               "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstu"
                               "vwxyz0123456789._@+/-") ||
      rest.find("..") != std::string_view::npos) {
    return {};
  }
  return package;
}

}  // namespace

struct RenderLibraries::Request {
  std::unique_ptr<network::SimpleURLLoader> loader;
  std::vector<Reply> replies;
};

RenderLibraries::RenderLibraries(
    scoped_refptr<network::SharedURLLoaderFactory> factory)
    : factory_(std::move(factory)), files_(kMaxFiles) {}

RenderLibraries::~RenderLibraries() = default;

// static
std::string RenderLibraries::UseBrowser(std::string html) {
  for (const auto& host : kHosts) {
    base::ReplaceSubstringsAfterOffset(&html, 0, host.address,
                                       base::StrCat({"/", host.path}));
  }
  return html;
}

// static
bool RenderLibraries::Handles(std::string_view path) {
  return FindHost(path);
}

// static
std::string_view RenderLibraries::MimeType(std::string_view path) {
  constexpr std::pair<std::string_view, std::string_view> kTypes[] = {
      {".css", "text/css"},      {".json", "application/json"},
      {".woff2", "font/woff2"},  {".woff", "font/woff"},
      {".svg", "image/svg+xml"}, {".png", "image/png"},
  };
  for (const auto& [ending, type] : kTypes) {
    if (path.ends_with(ending)) {
      return type;
    }
  }
  return "application/javascript";
}

void RenderLibraries::Load(std::string_view path, Reply reply) {
  std::string key(path);
  if (const auto known = files_.Get(key); known != files_.end()) {
    std::move(reply).Run(known->second);
    return;
  }
  if (const auto running = requests_.find(key); running != requests_.end()) {
    running->second->replies.push_back(std::move(reply));
    return;
  }
  const auto package = packages_.find(PackageOf(path));
  const auto* host = FindHost(path);
  if (!factory_ || !host || package == packages_.end() ||
      package->second >= kMaxFilesPerPackage) {
    std::move(reply).Run(nullptr);
    return;
  }
  ++package->second;

  auto request = std::make_unique<network::ResourceRequest>();
  request->url =
      GURL(base::StrCat({host->address, path.substr(host->path.size())}));
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  // The address of a file answers by itself.
  request->redirect_mode = network::mojom::RedirectMode::kError;
  request->referrer_policy = net::ReferrerPolicy::NO_REFERRER;
  request->do_not_prompt_for_login = true;
  // Keeps the files in a part of the cache that no site shares.
  const auto origin = url::Origin::Create(GURL(kAgentRenderOrigin));
  request->trusted_params.emplace().isolation_info =
      net::IsolationInfo::Create(net::IsolationInfo::RequestType::kOther,
                                 origin, origin, net::SiteForCookies());

  auto entry = std::make_unique<Request>();
  entry->loader =
      network::SimpleURLLoader::Create(std::move(request), kTraffic);
  entry->loader->SetTimeoutDuration(base::Seconds(12));
  entry->replies.push_back(std::move(reply));
  auto* loader = entry->loader.get();
  requests_.emplace(key, std::move(entry));
  loader->DownloadToString(
      factory_.get(),
      base::BindOnce(&RenderLibraries::OnLoaded, weak_factory_.GetWeakPtr(),
                     std::move(key)),
      kMaxFileBytes);
}

void RenderLibraries::Learn(std::string_view text) {
  std::string package;
  while (packages_.size() < kMaxPackages &&
         RE2::FindAndConsume(&text, PackagePattern(), &package)) {
    packages_.try_emplace(package, 0);
  }
}

void RenderLibraries::OnLoaded(std::string path,
                               std::optional<std::string> body) {
  auto node = requests_.extract(path);
  const auto* response = node.mapped()->loader->ResponseInfo();
  scoped_refptr<base::RefCountedString> file;
  // A host answers a wrong address with a page.
  if (body && !body->empty() && response &&
      response->mime_type != "text/html") {
    if (MimeType(path) == "application/javascript") {
      Learn(*body);
    }
    file = base::MakeRefCounted<base::RefCountedString>(std::move(*body));
    files_.Put(std::move(path), file);
  }
  for (auto& reply : node.mapped()->replies) {
    std::move(reply).Run(file);
  }
}

}  // namespace krypton_agent
