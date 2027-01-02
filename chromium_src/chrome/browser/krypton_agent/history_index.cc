#include "chrome/browser/krypton_agent/history_index.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

#include "base/base64.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/json/values_util.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/rand_util.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/krypton_agent/chat_store.h"
#include "chrome/browser/krypton_agent/launch_authorization.h"
#include "components/os_crypt/async/common/encryptor.h"

namespace krypton_agent {
namespace {

constexpr size_t kMaximumIndexBytes = 4 * 1024 * 1024;
constexpr size_t kMaximumSessions = 4096;
constexpr size_t kKeyBytes = 32;
// For a temporary chat that no window could delete, such as after a crash.
constexpr base::TimeDelta kTemporaryLifetime = base::Days(1);

base::FilePath IndexPath(const base::FilePath& profile_path) {
  return profile_path.AppendASCII("krypton-agent-index.json");
}

bool IsId(std::string_view id) {
  return !id.empty() && id.size() <= 128 &&
         std::ranges::all_of(id, [](char ch) {
           return base::IsAsciiAlpha(ch) || base::IsAsciiDigit(ch) ||
                  ch == '-' || ch == '_';
         });
}

bool IsProviderReference(std::string_view reference) {
  return !reference.empty() && reference.size() <= 256 &&
         std::ranges::all_of(reference,
                             [](char ch) { return ch > ' ' && ch < '\x7f'; });
}

bool IsProfileToken(std::string_view token) {
  return token.size() == 32 && std::ranges::all_of(token, [](char ch) {
           return base::IsHexDigit(ch);
         });
}

std::optional<base::DictValue> ReadIndex(const base::FilePath& path) {
  std::string json;
  if (!base::ReadFileToStringWithMaxSize(path, &json, kMaximumIndexBytes)) {
    return std::nullopt;
  }
  auto index = base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!index || index->FindInt("version") != 1) {
    return std::nullopt;
  }
  const auto* token = index->FindString("profile_token");
  const auto* sessions = index->FindDict("sessions");
  if (!token || !IsProfileToken(*token) || !sessions ||
      sessions->size() > kMaximumSessions ||
      !index->FindString("credential_key")) {
    return std::nullopt;
  }
  for (const auto [id, value] : *sessions) {
    const auto* session = value.GetIfDict();
    if (!IsId(id) || !session || !session->FindString("key") ||
        !session->FindString("title") ||
        !base::ValueToTime(session->Find("created")) ||
        !base::ValueToTime(session->Find("activity"))) {
      return std::nullopt;
    }
  }
  return index;
}

bool WriteIndex(const base::FilePath& path, const base::DictValue& index) {
  const auto json = base::WriteJson(index);
  return json && json->size() <= kMaximumIndexBytes &&
         base::ImportantFileWriter::WriteFileAtomically(path, *json);
}

std::optional<std::string> Encrypt(const os_crypt_async::Encryptor& encryptor,
                                   const std::string& plaintext) {
  auto cipher = encryptor.EncryptString(plaintext);
  return cipher ? std::make_optional(base::Base64Encode(*cipher))
                : std::nullopt;
}

std::optional<std::string> Decrypt(const os_crypt_async::Encryptor& encryptor,
                                   const std::string& ciphertext) {
  auto bytes = base::Base64Decode(ciphertext);
  return bytes ? encryptor.DecryptData(*bytes) : std::nullopt;
}

std::optional<base::DictValue> ReadOrCreateIndex(
    const base::FilePath& path,
    const os_crypt_async::Encryptor& encryptor) {
  if (base::PathExists(path)) {
    return ReadIndex(path);
  }
  auto key = Encrypt(encryptor, base::RandBytesAsString(kKeyBytes));
  if (!key) {
    return std::nullopt;
  }
  return base::DictValue()
      .Set("version", 1)
      .Set("profile_token",
           base::ToLowerASCII(base::HexEncode(base::RandBytesAsVector(16))))
      .Set("credential_key", std::move(*key))
      .Set("sessions", base::DictValue());
}

base::TimeDelta Period(int days) {
  constexpr std::array allowed{1, 7, 30, 90};
  return std::ranges::contains(allowed, days) ? base::Days(days)
                                              : base::TimeDelta::Max();
}

HistoryContext MakeContext(const base::DictValue& index,
                           std::string_view credential_key) {
  return {.profile_token = *index.FindString("profile_token"),
          .credential_key = base::Base64Encode(credential_key)};
}

ProviderSessionRef ReadProviderSession(const base::DictValue& session) {
  const auto* id = session.FindString("provider_session_id");
  const auto* thread = session.FindString("native_thread_id");
  return id && thread ? ProviderSessionRef{*id, *thread} : ProviderSessionRef();
}

std::optional<std::string> EncryptTitle(
    const os_crypt_async::Encryptor& encryptor,
    std::string_view title) {
  std::string text;
  base::TruncateUTF8ToByteSize(
      base::TrimWhitespaceASCII(title, base::TrimPositions::TRIM_ALL), 128,
      &text);
  return Encrypt(encryptor, text.empty() ? "New session" : text);
}

}  // namespace

scoped_refptr<base::SequencedTaskRunner> HistoryTaskRunner() {
  static const base::NoDestructor<scoped_refptr<base::SequencedTaskRunner>>
      runner(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskShutdownBehavior::BLOCK_SHUTDOWN}));
  return *runner;
}

std::optional<HistoryContext> PrepareSettingsContext(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  if (!encryptor || !encryptor->IsEncryptionAvailable()) {
    return std::nullopt;
  }
  const auto path = IndexPath(profile_path);
  const bool exists = base::PathExists(path);
  auto index = ReadOrCreateIndex(path, *encryptor);
  if (!index || (!exists && !WriteIndex(path, *index))) {
    return std::nullopt;
  }
  const auto key = Decrypt(*encryptor, *index->FindString("credential_key"));
  if (!key || key->size() != 32) {
    return std::nullopt;
  }
  return MakeContext(*index, *key);
}

std::optional<HistoryContext> CreateHistorySession(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor,
    NewHistorySession session) {
  if (!encryptor || !encryptor->IsEncryptionAvailable() || !IsId(session.id)) {
    return std::nullopt;
  }
  const auto path = IndexPath(profile_path);
  auto index = ReadOrCreateIndex(path, *encryptor);
  if (!index) {
    return std::nullopt;
  }
  auto& sessions = *index->FindDict("sessions");
  if (sessions.size() >= kMaximumSessions || sessions.contains(session.id)) {
    return std::nullopt;
  }
  const auto credential_key =
      Decrypt(*encryptor, *index->FindString("credential_key"));
  const auto raw_key = base::RandBytesAsString(kKeyBytes);
  auto encrypted_key = Encrypt(*encryptor, raw_key);
  auto title = EncryptTitle(*encryptor, session.title);
  if (!credential_key || credential_key->size() != kKeyBytes ||
      !encrypted_key || !title) {
    return std::nullopt;
  }
  const auto now = base::Time::Now();
  auto record = base::DictValue()
                    .Set("provider", std::move(session.provider))
                    .Set("model", std::move(session.model))
                    .Set("space", std::move(session.space))
                    .Set("created", base::TimeToValue(now))
                    .Set("activity", base::TimeToValue(now))
                    .Set("archived", false)
                    .Set("title", std::move(*title))
                    .Set("key", std::move(*encrypted_key));
  if (session.temporary) {
    record.Set("temporary", true);
  }
  sessions.Set(session.id, std::move(record));
  if (!WriteIndex(path, *index)) {
    return std::nullopt;
  }
  auto context = MakeContext(*index, *credential_key);
  context.chat_key = raw_key;
  return context;
}

std::optional<HistoryContext> ResumeHistorySession(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor,
    NewHistorySession session) {
  auto index = ReadIndex(IndexPath(profile_path));
  const auto* record =
      index ? index->FindDict("sessions")->FindDict(session.id) : nullptr;
  if (!record || !encryptor) {
    return std::nullopt;
  }
  auto provider_session = ReadProviderSession(*record);
  if (provider_session.session.empty()) {
    return std::nullopt;
  }
  const auto* provider = record->FindString("provider");
  const auto* model = record->FindString("model");
  if (!provider || *provider != session.provider || !model ||
      *model != session.model) {
    return std::nullopt;
  }
  auto key = Decrypt(*encryptor, *record->FindString("key"));
  auto credential_key =
      Decrypt(*encryptor, *index->FindString("credential_key"));
  if (!key || key->size() != kKeyBytes || !credential_key ||
      credential_key->size() != kKeyBytes) {
    return std::nullopt;
  }
  auto context = MakeContext(*index, *credential_key);
  context.chat_key = std::move(*key);
  context.provider_session = std::move(provider_session);
  context.instruction_like =
      record->FindBool("instruction_like").value_or(false);
  return context;
}

std::optional<base::ListValue> ListHistory(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor) {
  const auto path = IndexPath(profile_path);
  if (!base::PathExists(path)) {
    return base::ListValue();
  }
  auto index = ReadIndex(path);
  if (!index || !encryptor) {
    return std::nullopt;
  }
  base::ListValue sessions;
  for (const auto [id, value] : *index->FindDict("sessions")) {
    if (value.GetDict().FindBool("temporary").value_or(false)) {
      continue;
    }
    auto session = value.GetDict().Clone();
    auto title = Decrypt(*encryptor, *session.FindString("title"));
    session.Remove("key");
    if (!title) {
      return std::nullopt;
    }
    session.Set("title", std::move(*title));
    session.Set("session_id", id);
    sessions.Append(std::move(session));
  }
  return sessions;
}

std::optional<base::DictValue> ReadSavedChat(
    const base::FilePath& profile_path,
    scoped_refptr<os_crypt_async::Encryptor> encryptor,
    const std::string& session_id,
    int after) {
  auto index = ReadIndex(IndexPath(profile_path));
  const auto* session =
      index ? index->FindDict("sessions")->FindDict(session_id) : nullptr;
  if (!session || !encryptor || after < 0) {
    return std::nullopt;
  }
  const auto key = Decrypt(*encryptor, *session->FindString("key"));
  if (!key || key->size() != kKeyBytes) {
    return std::nullopt;
  }
  auto page =
      ReadChat(profile_path, session_id, *key, static_cast<uint32_t>(after));
  if (page) {
    page->Set("recoverable", !ReadProviderSession(*session).session.empty());
  }
  return page;
}

bool UpdateHistorySession(const base::FilePath& profile_path,
                          const std::string& session_id,
                          bool instruction_like,
                          std::optional<ProviderSessionRef> provider_session) {
  const auto path = IndexPath(profile_path);
  auto index = ReadIndex(path);
  auto* session =
      index ? index->FindDict("sessions")->FindDict(session_id) : nullptr;
  if (!session) {
    return false;
  }
  session->Set("activity", base::TimeToValue(base::Time::Now()));
  session->Remove("unarchived");
  if (instruction_like) {
    session->Set("instruction_like", true);
  }
  if (provider_session && IsProviderReference(provider_session->session) &&
      IsProviderReference(provider_session->thread)) {
    session->Set("provider_session_id", std::move(provider_session->session));
    session->Set("native_thread_id", std::move(provider_session->thread));
  }
  return WriteIndex(path, *index);
}

bool NameHistorySession(const base::FilePath& profile_path,
                        scoped_refptr<os_crypt_async::Encryptor> encryptor,
                        const std::string& session_id,
                        const std::string& title) {
  const auto path = IndexPath(profile_path);
  auto index = ReadIndex(path);
  auto* session =
      index ? index->FindDict("sessions")->FindDict(session_id) : nullptr;
  auto encrypted = session && encryptor && encryptor->IsEncryptionAvailable()
                       ? EncryptTitle(*encryptor, title)
                       : std::nullopt;
  if (!encrypted) {
    return false;
  }
  session->Set("title", std::move(*encrypted));
  return WriteIndex(path, *index);
}

bool ArchiveHistorySession(const base::FilePath& profile_path,
                           const std::string& session_id,
                           bool archived) {
  const auto path = IndexPath(profile_path);
  auto index = ReadIndex(path);
  auto* session =
      index ? index->FindDict("sessions")->FindDict(session_id) : nullptr;
  if (!session) {
    return false;
  }
  session->Set("archived", archived);
  session->Set("unarchived", !archived);
  return WriteIndex(path, *index);
}

std::optional<base::ListValue> DeleteHistoryRecords(
    const base::FilePath& profile_path,
    const std::optional<std::string>& session_id,
    const std::optional<std::string>& space_id) {
  const auto path = IndexPath(profile_path);
  base::ListValue deleted;
  if (!base::PathExists(path)) {
    return deleted;
  }
  auto index = ReadIndex(path);
  if (!index) {
    return std::nullopt;
  }
  auto& sessions = *index->FindDict("sessions");
  for (const auto [id, value] : sessions) {
    const auto* space = value.GetDict().FindString("space");
    if ((!session_id || id == *session_id) &&
        (!space_id || (space && *space == *space_id))) {
      deleted.Append(id);
    }
  }
  for (const auto& id : deleted) {
    sessions.Remove(id.GetString());
  }
  if (!deleted.empty() && !WriteIndex(path, *index)) {
    return std::nullopt;
  }
  DeleteChats(profile_path, deleted);
  return deleted;
}

std::optional<HistorySweep> SweepHistory(const base::FilePath& profile_path,
                                         HistoryRetention retention) {
  HistorySweep sweep{base::Time::Max(), base::ListValue()};
  const auto path = IndexPath(profile_path);
  if (!base::PathExists(path)) {
    return sweep;
  }
  auto index = ReadIndex(path);
  if (!index) {
    return std::nullopt;
  }
  const auto now = base::Time::Now();
  const auto archive = Period(retention.archive_after_days);
  const auto keep = Period(retention.delete_after_days);
  auto& sessions = *index->FindDict("sessions");
  bool dirty = false;
  for (auto [id, value] : sessions) {
    auto& session = value.GetDict();
    const auto activity = *base::ValueToTime(session.Find("activity"));
    const auto expire = session.FindBool("temporary").value_or(false)
                            ? kTemporaryLifetime
                            : keep;
    const auto deletion =
        expire.is_max() ? base::Time::Max() : activity + expire;
    if (deletion <= now) {
      sweep.deleted_ids.Append(id);
      continue;
    }
    sweep.next_deadline = std::min(sweep.next_deadline, deletion);
    if (archive >= expire || session.FindBool("archived").value_or(false) ||
        session.FindBool("unarchived").value_or(false)) {
      continue;
    }
    const auto archiving = activity + archive;
    if (archiving <= now) {
      session.Set("archived", true);
      dirty = true;
    } else {
      sweep.next_deadline = std::min(sweep.next_deadline, archiving);
    }
  }
  for (const auto& id : sweep.deleted_ids) {
    sessions.Remove(id.GetString());
  }
  if ((dirty || !sweep.deleted_ids.empty()) && !WriteIndex(path, *index)) {
    return std::nullopt;
  }
  DeleteChats(profile_path, sweep.deleted_ids);
  return sweep;
}

void DeleteProfileAgentData(const base::FilePath& profile_path) {
  const auto path = IndexPath(profile_path);
  auto index = ReadIndex(path);
  const bool erased = base::DeleteFile(path);
  DeleteAllChats(profile_path);
  if (!erased || !index) {
    return;
  }
  base::FilePath local;
  if (!GetLocalAppData(&local)) {
    return;
  }
  const auto root = local.AppendASCII("Krypton").AppendASCII("Agent");
  const auto& token = *index->FindString("profile_token");
  RemoveProviderSandboxes(token);
  // The sandbox sweep owns work and config deletion and skips live instances.
  for (const auto* folder : {"history", "secrets"}) {
    base::DeletePathRecursively(root.AppendASCII(folder).AppendASCII(token));
  }
}

}  // namespace krypton_agent
