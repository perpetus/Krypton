// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_JOURNAL_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_JOURNAL_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/memory/scoped_refptr.h"
#include "crypto/process_bound_string.h"

namespace leveldb {
class DB;
}
namespace os_crypt_async {
class Encryptor;
}

namespace krypton_ui {

struct SyncRecord {
  std::string key;
  crypto::SecureString value;
  // Encrypted on the disk with the system's key store.
  bool is_secret = false;
};

// What the sync module needs again after a restart. Everything here blocks.
class SyncJournal {
 public:
  // Opens the journal in `path`, or starts an empty one. Null if that fails.
  static std::unique_ptr<SyncJournal> Open(
      const base::FilePath& path,
      scoped_refptr<os_crypt_async::Encryptor> encryptor);
  // True if nothing is left of it.
  [[nodiscard]] static bool Erase(const base::FilePath& path);

  ~SyncJournal();
  SyncJournal(const SyncJournal&) = delete;
  SyncJournal& operator=(const SyncJournal&) = delete;

  // Nullopt if any record is damaged.
  [[nodiscard]] std::optional<std::vector<SyncRecord>> Read() const;
  // Writes all of it or nothing. True once it is durable.
  [[nodiscard]] bool Write(base::span<const SyncRecord> puts,
                           base::span<const std::string> deletes);

 private:
  SyncJournal(std::unique_ptr<leveldb::DB> database,
              scoped_refptr<os_crypt_async::Encryptor> encryptor);

  const std::unique_ptr<leveldb::DB> database_;
  const scoped_refptr<os_crypt_async::Encryptor> encryptor_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SYNC_SYNC_JOURNAL_H_
