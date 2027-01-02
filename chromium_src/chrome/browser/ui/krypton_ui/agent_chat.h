// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_CHAT_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_CHAT_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/chat/chat_look.h"
#include "chrome/browser/krypton_agent/session_options.h"
#include "chrome/browser/ui/krypton_ui/agent_activity.h"
#include "chrome/browser/ui/krypton_ui/agent_chat_tab.h"
#include "chrome/browser/ui/krypton_ui/agent_requests.h"
#include "chrome/browser/ui/krypton_ui/agent_transcript.h"
#include "krypton_ui/abi/agent.h"
#include "ui/gfx/geometry/rect.h"

class BrowserWindowInterface;
class GURL;
class Profile;

namespace krypton_ui {

class AgentProviders;
class AgentSavedChats;
class AgentUi;
class BrowserPlugins;

// What the user sends, and what answers it.
struct AgentQuestion {
  KrAgentProviderId provider = 0;
  // A KrAgentChoice of the model. Empty for its default.
  std::string reasoning;
  krypton_agent::ChatMessage message;
  // A tab that should have come along couldn't.
  bool page_left_out = false;
  // What the user allowed beforehand (KrAgentStartFlags), in an interface that
  // has the choice. The chat asks when it comes to that otherwise.
  std::optional<uint32_t> allowed;
};

// The chat that a window shows: its transcript, the session behind it and the
// tab that it fills. The transcript stays when a session ends, and the next
// question starts another one for it.
class AgentChat : public AgentRequests::Delegate {
 public:
  class Delegate {
   public:
    // Something that the assistant's state shows has changed.
    virtual void OnChatChanged() = 0;
    // The chat read a page with words of other people.
    virtual void OnUserContentSeen() = 0;
    // A drawing in the transcript offers `text` for the user's field.
    virtual void OnPromptSuggested(const std::string& text) = 0;
    // The task fits one of the user's own programs better, for `reason`.
    virtual void OnHandOverSuggested(const std::string& reason) = 0;

   protected:
    virtual ~Delegate() = default;
  };

  AgentChat(BrowserWindowInterface& window,
            AgentUi& ui,
            AgentProviders& providers,
            AgentSavedChats& saved,
            BrowserPlugins& plugins,
            Delegate& delegate);
  ~AgentChat() override;

  AgentChat(const AgentChat&) = delete;
  AgentChat& operator=(const AgentChat&) = delete;

  // Starts a chat. It fills the active tab if that shows the new tab page, and
  // with `in_new_tab` a tab of its own otherwise.
  void Ask(AgentQuestion question, bool in_new_tab);
  // Goes on with the chat on screen.
  bool Send(AgentQuestion question);
  // Goes on with a saved one.
  bool Resume(KrAgentRecordId id, AgentQuestion question);
  bool Open(KrAgentRecordId id);
  bool Stop();
  // Leaves an empty chat in the same place.
  void Close();
  // The user turned AI off.
  void Reset();
  // What the user asked here in their own words, with the tabs that came along.
  krypton_agent::ChatMessage TaskSoFar() const;
  // A program goes on with the task in a window of its own.
  void HandedOver(std::string_view program);
  // Gives the chat a tab of its own, or moves it beside the page.
  void FillTab(bool fill);
  // The tab whose page goes along with the next question, for an interface that
  // doesn't send the tabs with the question itself. Zero for none.
  bool Attach(KrTabId tab);

  void OnProvidersListed(bool listed);
  void OnSavedChatsChanged();

  // The chat is on screen now.
  void Publish();
  void SetBounds(const gfx::Rect& bounds);
  void SetLook(const krypton_agent::ChatLook& look);

  base::WeakPtr<AgentChat> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }
  AgentRequests& requests() { return requests_; }
  // Zero for an empty chat.
  KrAgentRecordId id() const { return shown_.id; }
  uint32_t status() const;
  bool busy() const;
  KrAgentProviderId provider() const;
  const std::string& model() const { return shown_.model; }
  const std::string& title() const { return shown_.title; }
  const std::string& notice() const { return shown_.notice; }
  const std::string& error() const { return shown_.error; }
  // Whether it shows a saved chat that no question followed yet.
  bool saved() const { return shown_.saved; }
  bool loading() const { return transcript_.busy(); }
  bool has_transcript() const;
  KrTabId context_tab() const;
  const AgentChatTab& tab() const { return tab_; }
  // The tab that the last session started in.
  tabs::TabHandle home() const { return home_; }

 private:
  struct Shown {
    Shown();
    Shown(Shown&&);
    Shown& operator=(Shown&&);
    ~Shown();

    KrAgentRecordId id = 0;
    // The saved chat, its provider's instance and the model it started with.
    // Empty until a session began.
    std::string session;
    std::string provider;
    std::string first_model;
    std::string model;
    std::string title;
    std::string notice;
    std::string error;
    // Questions in the transcript that no session got.
    std::string unsent;
    // What a program would get that takes the task over.
    std::string asked;
    std::vector<krypton_agent::ContextTab> tabs;
    uint32_t status = KR_AGENT_IDLE;
    bool saved = false;
    // The provider can go on where the session ended.
    bool recoverable = false;
    // A provider got one of its questions.
    bool began = false;
    // The profile's list had it.
    bool listed = false;
    // The profile doesn't keep it.
    bool temporary = false;
  };
  // A question that waits for the provider list or for its transcript.
  struct Pending {
    AgentQuestion question;
    bool shown = false;
  };

  // AgentRequests::Delegate:
  void OnRequestsChanged() override;
  void OnHandoffDeclined() override;

  Profile& profile() const;
  void Begin(AgentQuestion question);
  void ShowPending();
  void Continue();
  void RememberTask(const krypton_agent::ChatMessage& message);
  // Why no session can answer `question`. Empty when one started.
  std::string_view Start(AgentQuestion question);
  void Fail(std::string_view reason);
  // Leaves the transcript of a session that still runs.
  void EndSession();
  void TakeThread();
  void MakeCard();
  // Answers what the user does in a transcript that has no session.
  void HandleCard();
  void AddNotice(std::string_view text);
  // Adds the tab of Attach() where the question brings none.
  void AttachPage(AgentQuestion& question);
  void OpenStartPage();
  // Fills the active tab if that shows the new tab page. Otherwise the chat
  // stands beside the page.
  void Place();

  void OnEvent(unsigned generation, base::DictValue event);
  void OnState(std::string_view state);
  void OnReview(unsigned generation,
                base::DictValue action,
                AgentRequests::Decision decision);
  void OnHandoff(unsigned generation,
                 std::string reason,
                 std::string page,
                 AgentRequests::Decision decision);
  void OnReviewSignIn(unsigned generation,
                      std::string site,
                      AgentRequests::SignInAnswer answer);
  void OnPromptSuggested(std::string text);
  void OnTranscript(AgentTranscript::Result result, int sequence);
  void OnTabLost(bool closed);
  void OnLink(const GURL& url);
  void OnLinkReviewed(const GURL& url, bool allowed);

  const raw_ref<BrowserWindowInterface> window_;
  const raw_ref<AgentUi> ui_;
  const raw_ref<AgentProviders> providers_;
  const raw_ref<AgentSavedChats> saved_;
  const raw_ref<BrowserPlugins> plugins_;
  const raw_ref<Delegate> delegate_;
  AgentRequests requests_;
  AgentActivity activity_;
  AgentChatTab tab_;
  tabs::TabHandle home_ = tabs::TabHandle::Null();
  tabs::TabHandle context_tab_ = tabs::TabHandle::Null();
  Shown shown_;
  std::optional<Pending> pending_;
  // Here while no session runs.
  krypton_agent::ChatThread thread_;
  AgentTranscript transcript_;  // Writes into `thread_`.
  gfx::Rect bounds_;
  krypton_agent::ChatLook look_;
  // The session whose events count.
  unsigned generation_ = 0;
  bool link_pending_ = false;
  base::WeakPtrFactory<AgentChat> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_CHAT_H_
