// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "components/viz/host/startup_shaders.h"

#include <optional>
#include <string_view>

#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/hash/hash.h"
#include "base/location.h"
#include "base/memory/ref_counted.h"
#include "base/numerics/byte_conversions.h"
#include "base/pickle.h"
#include "base/synchronization/lock.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/trace_event/trace_event.h"

namespace viz {
namespace {

constexpr int kFormat = 1;
// Compiled after this, a shader belongs to the page, not to the first frames.
constexpr base::TimeDelta kStartup = base::Seconds(3);
constexpr base::TimeDelta kSaveDelay = base::Seconds(10);
constexpr size_t kMaxShaders = 64;
constexpr size_t kMaxBytes = 1024 * 1024;

// The file is a hash of the pickle that follows it, so that a damaged file is
// ignored instead of handing the driver damaged binaries.
std::vector<StartupShaders::Shader> Read(const base::FilePath& file) {
  TRACE_EVENT0("gpu", "StartupShaders::Read");
  std::vector<StartupShaders::Shader> shaders;
  const std::optional<std::vector<uint8_t>> bytes =
      base::ReadFileToBytesWithMaxSize(file, 2 * kMaxBytes);
  if (!bytes || bytes->size() <= sizeof(uint32_t)) {
    return shaders;
  }
  const auto [hash, payload] = base::span(*bytes).split_at<sizeof(uint32_t)>();
  if (base::U32FromLittleEndian(hash) != base::PersistentHash(payload)) {
    return shaders;
  }
  base::PickleIterator values = base::PickleIterator::WithData(payload);
  int format = 0;
  if (!values.ReadInt(&format) || format != kFormat) {
    return shaders;
  }
  std::string key;
  std::string binary;
  while (shaders.size() < kMaxShaders && values.ReadString(&key) &&
         values.ReadString(&binary)) {
    shaders.emplace_back(std::move(key), std::move(binary));
  }
  return shaders;
}

void Write(const base::FilePath& file,
           const std::vector<StartupShaders::Shader>& shaders) {
  base::Pickle pickle;
  pickle.WriteInt(kFormat);
  for (const auto& [key, binary] : shaders) {
    pickle.WriteString(key);
    pickle.WriteString(binary);
  }
  const auto hash =
      base::U32ToLittleEndian(base::PersistentHash(pickle.AsBytes()));
  std::string contents(base::as_string_view(base::span(hash)));
  contents.append(pickle.AsStringView());
  base::ImportantFileWriter::WriteFileAtomically(file, contents);
}

}  // namespace

// Filled on a worker and taken on the main thread, whose reply task may wait a
// long time behind the browser's own startup work.
struct StartupShaders::ReadResult
    : public base::RefCountedThreadSafe<StartupShaders::ReadResult> {
  void Fill(const base::FilePath& file) {
    std::vector<Shader> read = Read(file);
    base::AutoLock guard(lock);
    shaders = std::move(read);
  }

  std::optional<std::vector<Shader>> Take() {
    base::AutoLock guard(lock);
    return std::exchange(shaders, std::nullopt);
  }

 private:
  friend class base::RefCountedThreadSafe<ReadResult>;
  ~ReadResult() = default;

  base::Lock lock;
  std::optional<std::vector<Shader>> shaders GUARDED_BY(lock);
};

// static
StartupShaders& StartupShaders::Get() {
  static base::NoDestructor<StartupShaders> instance;
  return *instance;
}

StartupShaders::StartupShaders() = default;
StartupShaders::~StartupShaders() = default;

void StartupShaders::Load(const base::FilePath& file) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!loaded_at_.is_null() || !file.IsAbsolute()) {
    return;
  }
  file_ = file;
  loaded_at_ = base::TimeTicks::Now();
  read_ = base::MakeRefCounted<ReadResult>();
  // Unretained is safe: the instance is never destroyed.
  base::ThreadPool::PostTaskAndReply(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_BLOCKING,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(&ReadResult::Fill, read_, file_),
      base::BindOnce(&StartupShaders::OnRead, base::Unretained(this)));
}

void StartupShaders::Deliver(std::string prefix, DeliverCallback deliver) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!read_) {
    return;
  }
  prefix_ = std::move(prefix);
  deliver_ = std::move(deliver);
  OnRead();
}

void StartupShaders::OnRead() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!read_ || !deliver_) {
    return;
  }
  std::optional<std::vector<Shader>> shaders = read_->Take();
  if (!shaders) {
    return;  // Still reading. This runs again as the reply.
  }
  read_.reset();
  TRACE_EVENT1("gpu", "StartupShaders::Deliver", "count", shaders->size());
  const DeliverCallback deliver = std::move(deliver_);
  for (Shader& shader : *shaders) {
    if (shader.first.starts_with(prefix_)) {
      deliver.Run(shader.first, shader.second);
      delivered_.push_back(std::move(shader));
    }
  }
}

void StartupShaders::Record(const std::string& key, const std::string& binary) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (loaded_at_.is_null() || file_.empty() ||
      base::TimeTicks::Now() - loaded_at_ > kStartup) {
    return;
  }
  if (recorded_.empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&StartupShaders::Save, base::Unretained(this)),
        kSaveDelay);
  }
  recorded_.insert_or_assign(key, binary);
}

void StartupShaders::Save() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  std::vector<Shader> shaders;
  size_t bytes = 0;
  const auto add = [&shaders, &bytes](Shader shader) {
    const size_t size = shader.first.size() + shader.second.size();
    if (shaders.size() < kMaxShaders && bytes + size <= kMaxBytes) {
      bytes += size;
      shaders.push_back(std::move(shader));
    }
  };
  // The newest go first, so a full file drops the ones no launch needs now.
  for (const auto& [key, binary] : recorded_) {
    add({key, binary});
  }
  for (Shader& shader : delivered_) {
    if (!recorded_.contains(shader.first)) {
      add(std::move(shader));
    }
  }
  delivered_.clear();
  recorded_.clear();
  if (file_.empty() || shaders.empty()) {
    return;
  }
  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&Write, file_, std::move(shaders)));
}

void StartupShaders::Discard() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  read_.reset();
  deliver_.Reset();
  delivered_.clear();
  recorded_.clear();
  const base::FilePath file = std::exchange(file_, base::FilePath());
  if (file.empty()) {
    return;
  }
  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
      base::BindOnce(base::IgnoreResult(&base::DeleteFile), file));
}

}  // namespace viz
