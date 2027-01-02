#ifndef CHROME_BROWSER_KRYPTON_AGENT_CHAT_STORE_H_
#define CHROME_BROWSER_KRYPTON_AGENT_CHAT_STORE_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/values.h"
#include "crypto/aead.h"

namespace krypton_agent {

// The saved text of chats: one file per chat in the profile folder, which only
// grows. Every record is encrypted with the chat's own key, so the text is gone
// once the key has left the history index. All of it runs on
// HistoryTaskRunner().
//
// A record is a little-endian header {uint32 size, uint32 number}, a nonce and
// the encrypted JSON {at, kind, data}. `size` counts what follows the header.
// The number starts at 1 and is authenticated with the chat's ID, so a record
// can't move to another place or chat.

// Adds to one chat. It opens the file once, so that a chat deleted meanwhile
// doesn't come back.
class ChatWriter {
 public:
  ChatWriter(const base::FilePath& profile_path,
             std::string chat_id,
             std::string_view key);
  ~ChatWriter();
  ChatWriter(const ChatWriter&) = delete;
  ChatWriter& operator=(const ChatWriter&) = delete;

  void Append(std::string kind, base::DictValue data);

 private:
  const std::string chat_id_;
  const crypto::Aead cipher_;
  base::File file_;
  int64_t end_ = 0;
  uint32_t last_ = 0;
};

// The records after number `after`, as {events: [{seq, at, kind, data}]}, with
// `continuation` when there are more.
std::optional<base::DictValue> ReadChat(const base::FilePath& profile_path,
                                        const std::string& chat_id,
                                        std::string_view key,
                                        uint32_t after);

void DeleteChats(const base::FilePath& profile_path,
                 const base::ListValue& chat_ids);
void DeleteAllChats(const base::FilePath& profile_path);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_CHAT_STORE_H_
