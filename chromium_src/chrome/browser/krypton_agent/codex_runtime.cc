// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/krypton_agent/codex_runtime.h"

#include <string_view>
#include <utility>

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/process/process.h"
#include "base/strings/strcat.h"
#include "base/system/sys_info.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/unguessable_token.h"
#include "build/build_config.h"
#include "chrome/browser/krypton_agent/launch_authorization.h"
#include "chrome/browser/krypton_models/files.h"
#include "net/base/load_flags.h"
#include "net/base/net_errors.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "url/gurl.h"

namespace krypton_agent {
namespace {

struct Package {
  std::string_view version;
  std::string_view url;
  std::string_view sha256;
  uint64_t size;
};

// The release that the component's own list of providers names. Both change
// together.
constexpr Package kPackage{
    .version = "0.166.0",
#if defined(ARCH_CPU_ARM64)
    .url =
        "https://github.com/openai/codex/releases/download/rust-v0.166.0/"
        "codex-package-aarch64-pc-windows-msvc.tar.gz",
    .sha256 =
        "9383152a72f97bb5dd148493c8214e4fed38d805aa2c3297cb3739f7f130becf",
    .size = 187024318,
#else
    .url =
        "https://github.com/openai/codex/releases/download/rust-v0.166.0/"
        "codex-package-x86_64-pc-windows-msvc.tar.gz",
    .sha256 =
        "d559bb88e74d471265857b93b7f19bc250dae527673b9191b33534478093f6bc",
    .size = 202589789,
#endif
};

// The package and what comes out of it, with some room.
constexpr int64_t kSpaceNeeded = int64_t{900} * 1024 * 1024;
constexpr base::TimeDelta kDownloadLimit = base::Minutes(30);
constexpr base::TimeDelta kUnpackLimit = base::Minutes(5);

constexpr net::NetworkTrafficAnnotationTag kTraffic =
    net::DefineNetworkTrafficAnnotation("krypton_agent_codex_runtime", R"(
      semantics {
        sender: "Krypton Agent"
        description: "Downloads Codex from its makers, for a user who wants "
          "to use it in the AI chat and doesn't have it."
        trigger: "The user presses the button that connects Codex, which says "
          "how much will be downloaded."
        data: "No cookies, page content, credentials, or model prompts."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting: "AI agent in Krypton's privacy settings. It is off by default."
        policy_exception_justification: "The user asks for each download."
      })");

// %LOCALAPPDATA%\Krypton\Agent\runtimes\codex. Empty when it can't be made.
base::FilePath PrepareFolder() {
  base::FilePath local;
  if (!GetLocalAppData(&local) || !PrepareAgentPrivateDirectories(local)) {
    return {};
  }
  const auto folder = local.AppendASCII("Krypton")
                          .AppendASCII("Agent")
                          .AppendASCII("runtimes")
                          .AppendASCII("codex");
  return base::CreateDirectory(folder) && !base::IsLink(folder) &&
                 !base::IsLink(folder.DirName())
             ? folder
             : base::FilePath();
}

// The file for the download, which has the name of none of the releases.
base::expected<base::FilePath, CodexRuntime::Result> PrepareArchive() {
  const auto folder = PrepareFolder();
  if (folder.empty()) {
    return base::unexpected(CodexRuntime::Result::kFailed);
  }
  const auto space = base::SysInfo::AmountOfFreeDiskSpace(folder);
  if (space && *space < kSpaceNeeded) {
    return base::unexpected(CodexRuntime::Result::kNoSpace);
  }
  return folder.AppendASCII(
      base::StrCat({base::UnguessableToken::Create().ToString(), ".partial"}));
}

base::FilePath ProgramIn(const base::FilePath& release) {
  return release.AppendASCII("bin").AppendASCII("codex.exe");
}

// Windows' own tar unpacks it. The package was checked before.
bool Unpack(const base::FilePath& archive, const base::FilePath& folder) {
  base::FilePath system;
  if (!base::PathService::Get(base::DIR_SYSTEM, &system) ||
      !base::CreateDirectory(folder)) {
    return false;
  }
  base::CommandLine command(system.AppendASCII("tar.exe"));
  command.AppendArg("-xzf");
  command.AppendArgPath(archive);
  command.AppendArg("-C");
  command.AppendArgPath(folder);
  base::LaunchOptions options;
  options.start_hidden = true;
  options.current_directory = folder;
  const auto process = base::LaunchProcess(command, options);
  int code = -1;
  if (process.IsValid() &&
      !process.WaitForExitWithTimeout(kUnpackLimit, &code)) {
    process.Terminate(/*exit_code=*/1, /*wait=*/true);
  }
  return code == 0 && base::PathExists(ProgramIn(folder));
}

// Older versions and what a stopped download left.
void RemoveOthers(const base::FilePath& folder, const base::FilePath& keep) {
  base::FileEnumerator entries(
      folder, /*recursive=*/false,
      base::FileEnumerator::FILES | base::FileEnumerator::DIRECTORIES);
  for (auto entry = entries.Next(); !entry.empty(); entry = entries.Next()) {
    if (entry != keep) {
      // A program that still runs keeps its files until the next time.
      base::DeletePathRecursively(entry);
    }
  }
}

CodexRuntime::Result Install(const base::FilePath& archive) {
  using Result = CodexRuntime::Result;
  const auto folder = archive.DirName();
  const auto release = folder.AppendASCII(kPackage.version);
  auto result = Result::kNotVerified;
  if (krypton::models::VerifyFile(archive, kPackage.size, kPackage.sha256,
                                  kPackage.size)) {
    const auto unpacked = archive.AddExtensionASCII("unpacked");
    // The name of the version stands only on a whole one.
    result = Unpack(archive, unpacked) &&
                     base::DeletePathRecursively(release) &&
                     base::Move(unpacked, release)
                 ? Result::kReady
                 : Result::kFailed;
  }
  RemoveOthers(folder, release);
  return result;
}

}  // namespace

// static
uint64_t CodexRuntime::DownloadBytes() {
  return kPackage.size;
}

CodexRuntime::CodexRuntime(
    scoped_refptr<network::SharedURLLoaderFactory> factory,
    Progress progress,
    Done done)
    : progress_(std::move(progress)), done_(std::move(done)) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()}, base::BindOnce(&PrepareArchive),
      base::BindOnce(&CodexRuntime::OnPrepared, weak_factory_.GetWeakPtr(),
                     std::move(factory)));
}

CodexRuntime::~CodexRuntime() {
  loader_.reset();
  if (!archive_.empty()) {
    base::ThreadPool::PostTask(FROM_HERE, {base::MayBlock()},
                               base::GetDeleteFileCallback(archive_));
  }
}

void CodexRuntime::OnPrepared(
    scoped_refptr<network::SharedURLLoaderFactory> factory,
    base::expected<base::FilePath, Result> archive) {
  if (!archive.has_value() || !factory) {
    Finish(archive.error_or(Result::kFailed));
    return;
  }
  archive_ = *std::move(archive);
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = GURL(kPackage.url);
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_DISABLE_CACHE;
  loader_ = network::SimpleURLLoader::Create(std::move(request), kTraffic);
  loader_->SetTimeoutDuration(kDownloadLimit);
  loader_->SetRetryOptions(
      2, network::SimpleURLLoader::RETRY_ON_NETWORK_CHANGE |
             network::SimpleURLLoader::RETRY_ON_NAME_NOT_RESOLVED);
  loader_->SetOnDownloadProgressCallback(base::BindRepeating(
      [](CodexRuntime* self, uint64_t downloaded) {
        const int percent = static_cast<int>(downloaded * 100 / kPackage.size);
        if (std::exchange(self->percent_, percent) != percent) {
          self->progress_.Run(Step::kDownloading, percent);
        }
      },
      base::Unretained(this)));
  progress_.Run(Step::kDownloading, 0);
  loader_->DownloadToFile(
      factory.get(),
      base::BindOnce(&CodexRuntime::OnDownloaded, base::Unretained(this)),
      archive_, static_cast<int64_t>(kPackage.size));
}

void CodexRuntime::OnDownloaded(base::FilePath archive) {
  const bool refused = loader_->NetError() == net::ERR_INSUFFICIENT_RESOURCES;
  loader_.reset();
  if (archive.empty()) {
    Finish(refused ? Result::kNotVerified : Result::kOffline);
    return;
  }
  progress_.Run(Step::kUnpacking, 100);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()}, base::BindOnce(&Install, archive_),
      base::BindOnce(&CodexRuntime::Finish, weak_factory_.GetWeakPtr()));
}

void CodexRuntime::Finish(Result result) {
  std::move(done_).Run(result);  // May delete this.
}

}  // namespace krypton_agent
