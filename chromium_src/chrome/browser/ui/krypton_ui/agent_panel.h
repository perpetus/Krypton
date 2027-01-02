// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PANEL_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PANEL_H_

#include <cstdint>
#include <optional>
#include <string>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "build/build_config.h"
#include "chrome/browser/krypton_agent/chat/chat_look.h"
#include "chrome/browser/ui/krypton_ui/agent_chat.h"
#include "chrome/browser/ui/krypton_ui/agent_providers.h"
#include "chrome/browser/ui/krypton_ui/agent_records.h"
#include "chrome/browser/ui/krypton_ui/agent_saved_chats.h"
#include "chrome/browser/ui/krypton_ui/agent_searches.h"
#include "chrome/browser/ui/krypton_ui/agent_sites.h"
#include "chrome/browser/ui/krypton_ui/agent_skills.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/web_contents_observer.h"
#include "krypton_ui/abi/agent.h"

#if BUILDFLAG(IS_WIN)
#include "chrome/browser/ui/krypton_ui/agent_programs.h"
#endif

struct KrAgentProgramAction;
class BrowserWindowInterface;
class Profile;

namespace krypton_agent {
enum class PermissionLevel;
}

namespace tabs {
class TabInterface;
}

namespace krypton_ui {

class BrowserPlugins;
class WindowSession;

// The assistant of one window: what the interface knows about it, and the
// commands that the user gives there.
class AgentPanel final : public AgentProviders::Delegate,
                         public AgentSavedChats::Delegate,
                         public AgentChat::Delegate,
                         public content::WebContentsObserver {
 public:
  AgentPanel(BrowserWindowInterface& window,
             WindowSession& session,
             BrowserPlugins& plugins);
  ~AgentPanel() override;

  // The interface takes calls from now on.
  void Start();
  void SetVisible(bool visible);
  void SetBounds(KrRect bounds);
  void SetLook(const krypton_agent::ChatLook& look);
  // For the older interface, which has no look for its chat.
  void SetDark(bool dark);
  void UpdateActiveTab();
  void PrivacyChanged();
  // The search bar opened for a search or for a chat.
  void FieldOpened(bool chat);
  bool Show();
  KrResult Command(const KrAgentCommand* command);
  KrResult Respond(KrAgentRecordId id, uint32_t decision);
  KrResult ActOnProgram(const KrAgentProgramAction* action);
  uint32_t SiteFlags(KrStr entry) const;
  // The title of the tab that the chat fills. Empty for others.
  std::string TitleFor(const tabs::TabInterface& tab) const;
  // Whether a new tab can be a chat of the older interface.
  bool has_own_tab() const { return enabled() && !ui_.has_bar_chat(); }

 private:
  // AgentProviders::Delegate:
  void OnProvidersChanged() override;
  void OnProvidersListed(bool listed) override;
  // AgentSavedChats::Delegate:
  void OnSavedChatsChanged() override;
  // AgentChat::Delegate:
  void OnChatChanged() override;
  void OnUserContentSeen() override;
  void OnPromptSuggested(const std::string& text) override;
  void OnHandOverSuggested(const std::string& reason) override;
  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void WebContentsDestroyed() override;

  Profile& profile() const;
  bool enabled() const;
  bool Run(const KrAgentCommand& command);
  bool RunSkill(const KrAgentCommand& command);
  bool Ask(const KrAgentCommand& command);
  bool FillTab(uint64_t value);
  // The older interface starts a chat with what the user allowed beforehand,
  // and only when its provider can answer at once.
  bool StartAllowed(const KrAgentCommand& command);
  bool ResumeAllowed(const KrAgentCommand& command);
  bool SetNextModel(const KrAgentCommand& command);
  bool SetFavoriteModel(const KrAgentCommand& command);
  bool SetPermission(std::optional<krypton_agent::PermissionLevel> level);
  bool SetFlag(const char* pref, uint64_t value);
  // `value` is within `first` and `last`.
  bool SetChoice(const char* pref,
                 uint64_t value,
                 uint64_t first,
                 uint64_t last);
  bool SetDays(const char* pref, uint64_t days);
  void OnSkillChanged(std::string_view problem);
  void OnPrefChanged();
  void PublishState();

  const raw_ref<BrowserWindowInterface> window_;
  const raw_ref<WindowSession> session_;
  AgentUi ui_;
  AgentProviders providers_;
  AgentSavedChats saved_;
  AgentSites sites_;
  AgentSkills skills_;
  AgentChat chat_;
  AgentSearches searches_;
#if BUILDFLAG(IS_WIN)
  AgentPrograms programs_;
#endif
  std::string skill_error_;
  PrefChangeRegistrar prefs_;
  base::WeakPtrFactory<AgentPanel> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PANEL_H_
