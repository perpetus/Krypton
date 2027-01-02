// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_RECORDS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_RECORDS_H_

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>

#include "base/memory/raw_ref.h"
#include "base/values.h"
#include "krypton_ui/abi/core/types.h"

struct KrShellUI;

namespace krypton_ui {

class WindowSession;

// The assistant's records as its component sends them.
using AgentRecords = std::map<KrAgentRecordId, base::DictValue>;

// Numbers for the names of records. A number never stands for two names.
class AgentIds {
 public:
  AgentIds();
  ~AgentIds();

  KrAgentRecordId For(std::string_view name);
  // A number for something that gets its name later.
  KrAgentRecordId Next() { return ++last_; }
  void Assign(std::string_view name, KrAgentRecordId id);
  // Zero for a name without a number.
  KrAgentRecordId Find(std::string_view name) const;
  void Clear() { ids_.clear(); }

 private:
  std::map<std::string, KrAgentRecordId, std::less<>> ids_;
  KrAgentRecordId last_ = 0;
};

// Which of the assistant's records the interface takes now.
class AgentUi {
 public:
  explicit AgentUi(WindowSession& session);

  // The chat is on screen.
  bool visible() const { return visible_; }
  void set_visible(bool visible) { visible_ = visible; }

  // Whether the search bar can be a chat. Such an interface needs the state,
  // the providers and the saved chats at all times.
  bool has_bar_chat() const;

  // The interface for the records above, and for all others.
  const KrShellUI* overview() const;
  const KrShellUI* chat() const;

  // Puts the chat on screen.
  bool Show(bool focus) const;

 private:
  const raw_ref<WindowSession> session_;
  bool visible_ = false;
};

namespace records {

// Empty for a missing value.
std::string_view Text(const base::DictValue& record, std::string_view key);
std::string_view Text(KrStr value);
KrStr ToKr(std::string_view value);
bool Fits(KrStr value, size_t max_bytes);
bool IsSet(const base::DictValue& record, std::string_view key);
uint32_t Flag(bool set, uint32_t bit);
const base::DictValue* Find(const AgentRecords& records, KrAgentRecordId id);

// Makes `current` the same as `next`, and tells what that changes.
template <typename Upsert, typename Remove>
void Reconcile(AgentRecords& current,
               AgentRecords next,
               Upsert upsert,
               Remove remove) {
  for (const auto& [id, record] : current) {
    if (!next.contains(id)) {
      remove(id);
    }
  }
  for (const auto& [id, record] : next) {
    const auto previous = current.find(id);
    if (previous == current.end() || previous->second != record) {
      upsert(id, record);
    }
  }
  current = std::move(next);
}

}  // namespace records
}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_RECORDS_H_
