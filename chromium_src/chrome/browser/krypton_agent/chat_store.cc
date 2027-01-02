#include "chrome/browser/krypton_agent/chat_store.h"

#include <array>
#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/json/values_util.h"
#include "base/numerics/byte_conversions.h"
#include "base/numerics/safe_conversions.h"
#include "base/rand_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"

namespace krypton_agent {
namespace {

constexpr size_t kHeaderBytes = 2 * sizeof(uint32_t);
constexpr size_t kNonceBytes = 12;
constexpr size_t kTagBytes = 16;
// A drawing with its pictures is the largest thing that a chat holds.
constexpr uint32_t kMaximumRecordBytes = 16 * 1024 * 1024;
constexpr int64_t kMaximumChatBytes = 256 * 1024 * 1024;
constexpr size_t kPageRecords = 256;
constexpr size_t kPageBytes = 4 * 1024 * 1024;

using Header = std::array<uint8_t, kHeaderBytes>;

struct RecordHeader {
  uint32_t size = 0;
  uint32_t number = 0;
};

base::FilePath ChatsFolder(const base::FilePath& profile_path) {
  return profile_path.AppendASCII("Krypton Agent Chats");
}

base::FilePath ChatPath(const base::FilePath& profile_path,
                        std::string_view chat_id) {
  return ChatsFolder(profile_path)
      .AppendASCII(base::StrCat({chat_id, ".chat"}));
}

std::string Place(std::string_view chat_id, uint32_t number) {
  return base::StrCat({chat_id, "\n", base::NumberToString(number)});
}

// The header at `offset`, if its record is complete and follows `last`.
std::optional<RecordHeader> ReadHeader(base::File& file,
                                       int64_t offset,
                                       int64_t length,
                                       uint32_t last) {
  Header bytes;
  if (!file.ReadAndCheck(offset, bytes)) {
    return std::nullopt;
  }
  const auto view = base::span(bytes);
  const RecordHeader header{
      .size = base::U32FromLittleEndian(view.first<4>()),
      .number = base::U32FromLittleEndian(view.last<4>())};
  const int64_t start = offset + static_cast<int64_t>(kHeaderBytes);
  if (header.size <= kNonceBytes + kTagBytes ||
      header.size > kMaximumRecordBytes || header.number != last + 1 ||
      header.size > length - start) {
    return std::nullopt;
  }
  return header;
}

std::optional<base::DictValue> ReadRecord(base::File& file,
                                          int64_t offset,
                                          const RecordHeader& header,
                                          std::string_view chat_id,
                                          const crypto::Aead& cipher) {
  std::vector<uint8_t> sealed(header.size);
  if (!file.ReadAndCheck(offset + static_cast<int64_t>(kHeaderBytes), sealed)) {
    return std::nullopt;
  }
  const auto [nonce, text] = base::span(sealed).split_at(kNonceBytes);
  const auto opened = cipher.Open(
      text, nonce, base::as_byte_span(Place(chat_id, header.number)));
  if (!opened) {
    return std::nullopt;
  }
  auto record = base::JSONReader::ReadDict(base::as_string_view(*opened),
                                           base::JSON_PARSE_RFC);
  if (!record || !record->FindString("kind") || !record->FindDict("data")) {
    return std::nullopt;
  }
  record->Set("seq", base::saturated_cast<int>(header.number));
  return record;
}

}  // namespace

ChatWriter::ChatWriter(const base::FilePath& profile_path,
                       std::string chat_id,
                       std::string_view key)
    : chat_id_(std::move(chat_id)),
      cipher_(crypto::Aead::AES_256_GCM, base::as_byte_span(key)) {
  if (!base::CreateDirectory(ChatsFolder(profile_path))) {
    return;
  }
  file_.Initialize(ChatPath(profile_path, chat_id_),
                   base::File::FLAG_OPEN_ALWAYS | base::File::FLAG_READ |
                       base::File::FLAG_WRITE |
                       base::File::FLAG_WIN_SHARE_DELETE);
  const int64_t length = file_.IsValid() ? file_.GetLength() : 0;
  while (const auto header = ReadHeader(file_, end_, length, last_)) {
    end_ += static_cast<int64_t>(kHeaderBytes) + header->size;
    last_ = header->number;
  }
  // A record that the browser didn't finish writing would hide later ones.
  if (length > end_ && !file_.SetLength(end_)) {
    file_.Close();
  }
}

ChatWriter::~ChatWriter() = default;

void ChatWriter::Append(std::string kind, base::DictValue data) {
  if (!file_.IsValid()) {
    return;
  }
  const auto json =
      base::WriteJson(base::DictValue()
                          .Set("at", base::TimeToValue(base::Time::Now()))
                          .Set("kind", std::move(kind))
                          .Set("data", std::move(data)));
  const uint32_t number = last_ + 1;
  if (!json || json->size() > kMaximumRecordBytes - kNonceBytes - kTagBytes) {
    return;
  }
  const auto nonce = base::RandBytesAsVector(kNonceBytes);
  const auto sealed = cipher_.Seal(base::as_byte_span(*json), nonce,
                                   base::as_byte_span(Place(chat_id_, number)));
  const auto size = static_cast<uint32_t>(nonce.size() + sealed.size());
  const auto bytes = static_cast<int64_t>(kHeaderBytes) + size;
  if (sealed.empty() || end_ + bytes > kMaximumChatBytes) {
    return;
  }
  std::vector<uint8_t> record;
  record.reserve(static_cast<size_t>(bytes));
  record.append_range(base::U32ToLittleEndian(size));
  record.append_range(base::U32ToLittleEndian(number));
  record.append_range(nonce);
  record.append_range(sealed);
  if (!file_.WriteAndCheck(end_, record)) {
    // What is left of it stays behind the end and is overwritten next time.
    return;
  }
  end_ += bytes;
  last_ = number;
}

std::optional<base::DictValue> ReadChat(const base::FilePath& profile_path,
                                        const std::string& chat_id,
                                        std::string_view key,
                                        uint32_t after) {
  base::File file(ChatPath(profile_path, chat_id),
                  base::File::FLAG_OPEN | base::File::FLAG_READ |
                      base::File::FLAG_WIN_SHARE_DELETE);
  if (!file.IsValid()) {
    return std::nullopt;
  }
  const crypto::Aead cipher(crypto::Aead::AES_256_GCM, base::as_byte_span(key));
  const int64_t length = file.GetLength();
  base::ListValue events;
  size_t read = 0;
  int64_t offset = 0;
  uint32_t last = 0;
  while (const auto header = ReadHeader(file, offset, length, last)) {
    if (header->number > after) {
      if (events.size() == kPageRecords ||
          (read > 0 && read + header->size > kPageBytes)) {
        return base::DictValue()
            .Set("events", std::move(events))
            .Set("continuation", base::saturated_cast<int>(last));
      }
      auto record = ReadRecord(file, offset, *header, chat_id, cipher);
      if (!record) {
        return std::nullopt;
      }
      events.Append(std::move(*record));
      read += header->size;
    }
    offset += static_cast<int64_t>(kHeaderBytes) + header->size;
    last = header->number;
  }
  return base::DictValue().Set("events", std::move(events));
}

void DeleteChats(const base::FilePath& profile_path,
                 const base::ListValue& chat_ids) {
  for (const auto& id : chat_ids) {
    base::DeleteFile(ChatPath(profile_path, id.GetString()));
  }
}

void DeleteAllChats(const base::FilePath& profile_path) {
  base::DeletePathRecursively(ChatsFolder(profile_path));
}

}  // namespace krypton_agent
