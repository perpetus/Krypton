// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_KRYPTON_AGENT_CODEX_RUNTIME_H_
#define CHROME_BROWSER_KRYPTON_AGENT_CODEX_RUNTIME_H_

#include <cstdint>
#include <memory>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace krypton_agent {

// Codex for someone who doesn't have it: the package that its makers publish,
// fetched from them in the version that the AI component was tried with. The
// browser checks it against a hash of its own before it unpacks anything. The
// component finds it beside its data, after the user's own installations.
class CodexRuntime {
 public:
  enum class Result { kReady, kOffline, kNoSpace, kNotVerified, kFailed };
  enum class Step { kDownloading, kUnpacking };
  // `percent` is that of the download.
  using Progress = base::RepeatingCallback<void(Step step, int percent)>;
  using Done = base::OnceCallback<void(Result)>;

  // What a user has to download.
  static uint64_t DownloadBytes();

  // Ends without `done` when it's destroyed.
  CodexRuntime(scoped_refptr<network::SharedURLLoaderFactory> factory,
               Progress progress,
               Done done);
  ~CodexRuntime();

  CodexRuntime(const CodexRuntime&) = delete;
  CodexRuntime& operator=(const CodexRuntime&) = delete;

 private:
  void OnPrepared(scoped_refptr<network::SharedURLLoaderFactory> factory,
                  base::expected<base::FilePath, Result> archive);
  void OnDownloaded(base::FilePath archive);
  void Finish(Result result);

  const Progress progress_;
  Done done_;
  int percent_ = 0;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  // The unfinished download.
  base::FilePath archive_;
  base::WeakPtrFactory<CodexRuntime> weak_factory_{this};
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_CODEX_RUNTIME_H_
