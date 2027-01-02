// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SAVED_CHATS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SAVED_CHATS_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"
#include "krypton_ui/abi/core/types.h"

class Profile;

namespace krypton_ui {

class AgentProviders;

// The chats that the profile keeps.
class AgentSavedChats {
 public:
  class Delegate {
   public:
    // The list or its error changed.
    virtual void OnSavedChatsChanged() = 0;

   protected:
    virtual ~Delegate() = default;
  };

  AgentSavedChats(Profile& profile,
                  AgentUi& ui,
                  AgentProviders& providers,
                  Delegate& delegate);
  ~AgentSavedChats();

  AgentSavedChats(const AgentSavedChats&) = delete;
  AgentSavedChats& operator=(const AgentSavedChats&) = delete;

  void Refresh();
  // The user turned AI off.
  void Reset();
  void Publish();

  const base::DictValue* Find(KrAgentRecordId id) const;
  // A number for a chat that isn't saved yet, and its session once it is.
  KrAgentRecordId NewId() { return ids_.Next(); }
  void Assign(std::string_view session, KrAgentRecordId id) {
    ids_.Assign(session, id);
  }
  // The chat that a session works on now. Empty for none.
  void SetActive(std::string_view session);

  bool SetArchived(KrAgentRecordId id, bool archived);
  bool Delete(KrAgentRecordId id);
  bool DeleteAll();
  // Deletes a chat that needs no place in the list.
  void Forget(const std::string& session);

  const std::string& error() const { return error_; }

 private:
  void OnList(unsigned generation, std::optional<base::ListValue> list);
  void OnChanged(bool success);

  const raw_ref<Profile> profile_;
  const raw_ref<AgentUi> ui_;
  const raw_ref<AgentProviders> providers_;
  const raw_ref<Delegate> delegate_;
  AgentIds ids_;
  AgentRecords chats_;
  AgentRecords published_;
  std::string active_;
  std::string error_;
  unsigned generation_ = 0;
  base::WeakPtrFactory<AgentSavedChats> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SAVED_CHATS_H_
