// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/sync/sync_journal.h"

#include <string_view>
#include <utility>

#include "base/containers/span.h"
#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_view_util.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "crypto/secure_util.h"
#include "third_party/leveldatabase/env_chromium.h"
#include "third_party/leveldatabase/leveldb_chrome.h"
#include "third_party/leveldatabase/src/include/leveldb/db.h"
#include "third_party/leveldatabase/src/include/leveldb/iterator.h"
#include "third_party/leveldatabase/src/include/leveldb/write_batch.h"

namespace krypton_ui {
namespace {

// What a key on the disk starts with.
constexpr std::string_view kPlain = "p:";
constexpr std::string_view kSecret = "s:";
// The journal is small, and so is each write.
constexpr size_t kWriteBufferSize = 512 * 1024;

leveldb_env::Options DatabaseOptions() {
  leveldb_env::Options options;
  options.create_if_missing = true;
  options.paranoid_checks = true;
  options.write_buffer_size = kWriteBufferSize;
  return options;
}

leveldb::Slice Slice(std::string_view text) {
  return leveldb::Slice(text.data(), text.size());
}

std::string_view View(const leveldb::Slice& slice) {
  return std::string_view(slice.data(), slice.size());
}

}  // namespace

// static
std::unique_ptr<SyncJournal> SyncJournal::Open(
    const base::FilePath& path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  std::unique_ptr<leveldb::DB> database;
  const auto status =
      leveldb_env::OpenDB(DatabaseOptions(), path.AsUTF8Unsafe(), &database);
  if (!status.ok()) {
    LOG(ERROR) << "Cannot open the sync journal";
    return nullptr;
  }
  return base::WrapUnique(
      new SyncJournal(std::move(database), std::move(encryptor)));
}

// static
bool SyncJournal::Erase(const base::FilePath& path) {
  const bool erased = leveldb_chrome::DeleteDB(path, DatabaseOptions()).ok();
  LOG_IF(ERROR, !erased) << "Cannot erase the sync journal";
  return erased;
}

SyncJournal::SyncJournal(std::unique_ptr<leveldb::DB> database,
                         scoped_refptr<os_crypt_async::Encryptor> encryptor)
    : database_(std::move(database)), encryptor_(std::move(encryptor)) {}

SyncJournal::~SyncJournal() = default;

std::optional<std::vector<SyncRecord>> SyncJournal::Read() const {
  leveldb::ReadOptions options;
  options.verify_checksums = true;
  options.fill_cache = false;
  const std::unique_ptr<leveldb::Iterator> row(database_->NewIterator(options));
  std::vector<SyncRecord> records;
  for (row->SeekToFirst(); row->Valid(); row->Next()) {
    const std::string_view key = View(row->key());
    const std::string_view value = View(row->value());
    if (key.starts_with(kPlain)) {
      records.push_back({std::string(key.substr(kPlain.size())),
                         crypto::SecureString(value), false});
    } else if (key.starts_with(kSecret)) {
      auto secret = encryptor_->DecryptData(base::as_byte_span(value));
      if (!secret) {
        LOG(ERROR) << "Cannot decrypt the sync journal";
        return std::nullopt;
      }
      records.push_back({std::string(key.substr(kSecret.size())),
                         crypto::SecureString(*secret), true});
      crypto::SecureZeroBuffer(base::as_writable_byte_span(*secret));
    }
  }
  if (!row->status().ok()) {
    LOG(ERROR) << "Cannot read the sync journal";
    return std::nullopt;
  }
  return records;
}

bool SyncJournal::Write(base::span<const SyncRecord> puts,
                        base::span<const std::string> deletes) {
  leveldb::WriteBatch batch;
  for (const std::string& key : deletes) {
    batch.Delete(base::StrCat({kPlain, key}));
    batch.Delete(base::StrCat({kSecret, key}));
  }
  for (const SyncRecord& record : puts) {
    if (!record.is_secret) {
      batch.Put(base::StrCat({kPlain, record.key}), Slice(record.value));
      continue;
    }
    std::string secret(record.value);
    const auto encrypted = encryptor_->EncryptString(secret);
    crypto::SecureZeroBuffer(base::as_writable_byte_span(secret));
    if (!encrypted) {
      LOG(ERROR) << "Cannot encrypt the sync journal";
      return false;
    }
    batch.Put(base::StrCat({kSecret, record.key}),
              Slice(base::as_string_view(*encrypted)));
  }
  leveldb::WriteOptions options;
  options.sync = true;
  const bool written = database_->Write(options, &batch).ok();
  LOG_IF(ERROR, !written) << "Cannot write the sync journal";
  return written;
}

}  // namespace krypton_ui
