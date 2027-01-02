#ifndef CHROME_BROWSER_KRYPTON_AGENT_HISTORY_INDEX_H_
#define CHROME_BROWSER_KRYPTON_AGENT_HISTORY_INDEX_H_

#include <optional>
#include <string>

#include "base/files/file_path.h"
#include "base/memory/scoped_refptr.h"
#include "base/time/time.h"
#include "base/values.h"

namespace base {
class SequencedTaskRunner;
}

namespace os_crypt_async {
class Encryptor;
}

namespace krypton_agent {

struct NewHistorySession {
  std::string id;
  std::string provider;
  std::string model;
  std::string space;
  std::string title;
  // It goes when the user closes it, and no list shows it.
  bool temporary = false;
};

// The provider's names for a session that it can reopen. They are opaque here.
struct ProviderSessionRef {
  std::string session;
  std::string thread;
};

struct HistoryContext {
  std::string profile_token;
  // What the AI component opens the profile's sign-in store with, in base64.
  std::string credential_key;
  // What the chat's text is encrypted with. Settings have none.
  std::string chat_key;
  // A saved chat continues the provider's own session.
  ProviderSessionRef provider_session;
  bool instruction_like = false;
};

struct HistoryRetention {
  int archive_after_days;
  int delete_after_days;
};

struct HistorySweep {
  base::Time next_deadline;
  base::ListValue deleted_ids;
};

// Profile index operations run on this sequence, including permanent deletion.
scoped_refptr<base::SequencedTaskRunner> HistoryTaskRunner();

std::optional<HistoryContext> PrepareSettingsContext(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor);
std::optional<HistoryContext> CreateHistorySession(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor,
    NewHistorySession session);
std::optional<HistoryContext> ResumeHistorySession(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor,
    NewHistorySession session);
std::optional<base::ListValue> ListHistory(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor);
// The records of a saved chat after the number `after`. See ReadChat;
// `recoverable` says whether the provider can continue it.
std::optional<base::DictValue> ReadSavedChat(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor,
    const std::string& session_id,
    int after);
bool UpdateHistorySession(const base::FilePath& profile_path,
                          const std::string& session_id,
                          bool instruction_like,
                          std::optional<ProviderSessionRef> provider_session);
// Gives a chat its name in the list of saved ones.
bool NameHistorySession(const base::FilePath& profile_path,
                        scoped_refptr<os_crypt_async::Encryptor> encryptor,
                        const std::string& session_id,
                        const std::string& title);
bool ArchiveHistorySession(const base::FilePath& profile_path,
                           const std::string& session_id,
                           bool archived);
std::optional<base::ListValue> DeleteHistoryRecords(
    const base::FilePath& profile_path,
    const std::optional<std::string>& session_id,
    const std::optional<std::string>& space_id);
std::optional<HistorySweep> SweepHistory(const base::FilePath& profile_path,
                                         HistoryRetention retention);
void DeleteProfileAgentData(const base::FilePath& profile_path);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_HISTORY_INDEX_H_
