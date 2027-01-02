// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_TRANSCRIPT_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_TRANSCRIPT_H_

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"

class Profile;

namespace krypton_agent {
class ChatCard;
struct TranscriptEntry;
}  // namespace krypton_agent

namespace krypton_ui {

// Reads a saved chat, page by page, into a transcript.
class AgentTranscript {
 public:
  enum class Result { kComplete, kPartly, kUnreadable };
  // Comes with the number of the last message.
  using Done = base::OnceCallback<void(Result result, int sequence)>;

  explicit AgentTranscript(Profile& profile);
  ~AgentTranscript();

  AgentTranscript(const AgentTranscript&) = delete;
  AgentTranscript& operator=(const AgentTranscript&) = delete;

  // `card` stays until `done` ran or Cancel() did.
  bool Open(std::string session, krypton_agent::ChatCard& card, Done done);
  void Cancel();
  bool busy() const { return !!card_; }

 private:
  bool Read(int cursor);
  void OnPage(int cursor, std::optional<base::DictValue> page);
  void Add(int sequence, const std::string& kind, const base::DictValue& data);
  void AddDrawing(const base::DictValue& data);
  void StartReply(int sequence, std::string_view text);
  // A turn's entries and drawings are saved before its answer. They get a
  // message of their own when no answer came.
  void FlushWork(int sequence);
  void Finish(Result result);

  const raw_ref<Profile> profile_;
  raw_ptr<krypton_agent::ChatCard> card_ = nullptr;
  std::string session_;
  std::vector<krypton_agent::TranscriptEntry> entries_;
  std::vector<base::DictValue> drawings_;
  // The card's IDs of the drawings on it, by the names that they were saved
  // with.
  std::map<std::string, std::string, std::less<>> shown_drawings_;
  // The last answer, whose sources come after it.
  std::string reply_id_;
  int sequence_ = 0;
  Done done_;
  base::WeakPtrFactory<AgentTranscript> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_TRANSCRIPT_H_
