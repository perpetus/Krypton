// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/tab_archive_references.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/tab_archive_store.h"

namespace krypton_ui {
namespace {

constexpr char kArchiveTaskRunnerKey[] = "krypton_ui.tab_archive_task_runner";

struct ArchiveTaskRunner : base::SupportsUserData::Data {
  scoped_refptr<base::SequencedTaskRunner> runner =
      base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN});
};

}  // namespace

scoped_refptr<base::SequencedTaskRunner> GetTabArchiveTaskRunner(
    Profile& profile) {
  auto* data = static_cast<ArchiveTaskRunner*>(
      profile.GetUserData(kArchiveTaskRunnerKey));
  if (!data) {
    auto created = std::make_unique<ArchiveTaskRunner>();
    data = created.get();
    profile.SetUserData(kArchiveTaskRunnerKey, std::move(created));
  }
  return data->runner;
}

void ReadArchiveContainerReferences(
    Profile& profile,
    base::OnceCallback<void(std::optional<std::vector<std::string>>)> done) {
  if (!profile.IsRegularProfile() || profile.IsOffTheRecord()) {
    std::move(done).Run(std::nullopt);
    return;
  }
  GetTabArchiveTaskRunner(profile)->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](const base::FilePath& path) {
            return TabArchiveStore(path).ReferencedPartitions();
          },
          profile.GetPath()),
      std::move(done));
}

}  // namespace krypton_ui
