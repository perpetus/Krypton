#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include <algorithm>
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/browser/actor/actor_keyed_service.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/krypton_agent/chat/chat_card.h"
#include "chrome/browser/krypton_agent/history_maintenance.h"
#include "chrome/browser/krypton_agent/history_prefs.h"
#include "chrome/browser/krypton_agent/programs/program_session.h"
#include "chrome/browser/krypton_agent/sidecar_process.h"
#include "chrome/browser/krypton_privacy_features/registry.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/krypton_privacy_features/privacy_features.h"
#include "components/os_crypt/async/browser/os_crypt_async.h"
#include "components/os_crypt/async/common/encryptor.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/web_contents.h"
#include "ui/gfx/geometry/rect.h"

#if BUILDFLAG(IS_WIN)
#include "chrome/browser/krypton_agent/programs/programs.h"
#endif

namespace krypton_agent {
namespace {

constexpr char kDevelopmentSwitch[] = "krypton-agent-dev-pipe";

std::unique_ptr<AgentSession>& DevelopmentSession() {
  static base::NoDestructor<std::unique_ptr<AgentSession>> session;
  return *session;
}

using WindowChats = std::map<SessionID, std::unique_ptr<AgentSession>>;

WindowChats& Chats() {
  static base::NoDestructor<WindowChats> chats;
  return *chats;
}

AgentSession* WindowChat(BrowserWindowInterface& window) {
  const auto it = Chats().find(window.GetSessionID());
  return it != Chats().end() && it->second->OwnsChatWindow(window)
             ? it->second.get()
             : nullptr;
}

void RemoveChat(SessionID window) {
  // The session ends after it has left the map.
  auto removed = Chats().extract(window);
}

void OnChatsDeleted(const base::FilePath& profile, const base::ListValue& ids) {
  for (const auto& [window, chat] : Chats()) {
    if (chat->profile_path() == profile) {
      chat->OnChatsDeleted(ids);
    }
  }
}

void CloseProfileChats(const base::FilePath& profile) {
  std::vector<SessionID> closing;
  for (const auto& [window, chat] : Chats()) {
    if (chat->profile_path() == profile) {
      closing.push_back(window);
    }
  }
  for (SessionID window : closing) {
    RemoveChat(window);
  }
}

base::CallbackListSubscription& OptInObserver() {
  static base::NoDestructor<base::CallbackListSubscription> observer;
  return *observer;
}

void KeepHistory() {
  StartHistoryMaintenance(base::BindRepeating([](const base::FilePath& profile,
                                                 base::ListValue ids) {
                            OnChatsDeleted(profile, ids);
                          }),
                          base::BindRepeating(&CloseProfileChats));
}

void StopPrograms() {
#if BUILDFLAG(IS_WIN)
  Programs::Get().StopAll();
#endif
}

void OnFeatureChanged(krypton::privacy::Id id) {
  if (id != krypton::privacy::Id::kAiAgent) {
    return;
  }
  if (IsProductionAgentEnabled()) {
    KeepHistory();
    return;
  }
  StopHistoryMaintenance();
  StopAgentSession();
  StopPrograms();
  EraseAllProfileAgentData(base::BindOnce([] {
    // The user can have turned it on again by now.
    if (!IsProductionAgentEnabled()) {
      RemoveAgentComponent();
    }
  }));
}
}  // namespace

bool CanStartAgentSession(BrowserWindowInterface& window) {
  const auto* profile = window.GetProfile();
  return profile && profile->IsRegularProfile() &&
         !window.IsDeleteScheduled() && !HasRunningAgentSession(window);
}

bool StartAgentSession(BrowserWindowInterface& window,
                       SessionOptions&& options,
                       SessionEvent events) {
  const auto& message = options.message;
  if (!IsProductionAgentEnabled() || !PinnedAgentComponent() || !events ||
      options.provider.empty() ||
      (message.text.empty() && options.resume_session_id.empty()) ||
      options.resume_session_id.size() > 128 ||
      !session::PromptFits(message.text) ||
      options.approved_program.executable.empty() ||
      !CanStartAgentSession(window)) {
    return false;
  }
  auto& profile = *window.GetProfile();
  if ((options.restricted_provider || options.provider_web_access) &&
      profile.GetPrefs()
              ->GetDict(kProviderConsents)
              .FindInt(options.provider)
              .value_or(0) < (options.isolation == ProviderIsolation::kJob ? 3
                              : options.provider_web_access ? 2
                                                            : 1)) {
    return false;
  }
  auto* service = actor::ActorKeyedService::Get(&profile);
  if (!service) {
    return false;
  }
  auto session = std::make_unique<AgentSession>(window, *service);
  auto* starting = session.get();
  Chats().insert_or_assign(window.GetSessionID(), std::move(session));
  starting->StartProduction(std::move(options), std::move(events));
  return true;
}

bool PlaceAgentChatCard(ChatCard& card,
                        BrowserWindowInterface& window,
                        const gfx::Rect& bounds) {
  if (bounds.IsEmpty()) {
    card.Detach();
    return true;
  }
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(&window);
  if (!browser_view) {
    return false;
  }
  // The shell's bounds are relative to the native client area, like the page
  // card's. Map them the way the page is mapped and keep them in the view.
  gfx::Rect placed = bounds;
  if (const auto origin =
          krypton_ui::ReadNativeClientOrigin(browser_view->GetWidget())) {
    placed.Offset(*origin - browser_view->GetBoundsInScreen().origin());
  }
  placed.Intersect(browser_view->GetLocalBounds());
  return !placed.IsEmpty() && card.SetPlacement(*browser_view, placed);
}

bool HasRunningAgentSession(BrowserWindowInterface& window) {
  auto* session = WindowChat(window);
  return session && !session->stopped();
}

bool IsAgentWorkingOnTab(tabs::TabInterface& tab) {
  const auto& development = DevelopmentSession();
  return std::ranges::any_of(Chats(),
                             [&tab](const auto& entry) {
                               return entry.second->ShowsWorkingOn(tab);
                             }) ||
         IsProgramWorkingOnTab(tab) ||
         (development && development->ShowsWorkingOn(tab));
}

bool HasAgentChat(BrowserWindowInterface& window) {
  auto* session = WindowChat(window);
  return session && session->chat_card();
}

bool StopAgentTurn(BrowserWindowInterface& window) {
  auto* session = WindowChat(window);
  if (!session || session->stopped()) {
    return false;
  }
  session->StopTurn();
  return true;
}

ChatThread TakeAgentChat(BrowserWindowInterface& window) {
  auto* session = WindowChat(window);
  if (!session || !session->stopped()) {
    return {};
  }
  auto thread = session->TakeThread();
  RemoveChat(window.GetSessionID());
  return thread;
}

void CloseAgentChat(BrowserWindowInterface& window) {
  if (WindowChat(window)) {
    RemoveChat(window.GetSessionID());
  }
}

bool SendAgentMessage(BrowserWindowInterface& window, ChatMessage message) {
  auto* session = WindowChat(window);
  return session && session->SendMessage(std::move(message));
}

bool SetAgentProviderConsent(Profile& profile,
                             std::string_view provider,
                             bool provider_web_access,
                             bool allowed,
                             bool job_only) {
  if (!profile.IsRegularProfile() || !IsProductionAgentEnabled() ||
      provider.empty() || provider.size() > 256) {
    return false;
  }
  ScopedDictPrefUpdate consents(profile.GetPrefs(), kProviderConsents);
  if (allowed) {
    consents->Set(provider, job_only ? 3 : provider_web_access ? 2 : 1);
  } else {
    consents->Remove(provider);
  }
  return true;
}

bool ListAgentSavedSessions(Profile& profile, AgentHistoryList reply) {
  if (!profile.IsRegularProfile() || !IsProductionAgentEnabled() || !reply) {
    return false;
  }
  auto* os_crypt = g_browser_process->os_crypt_async();
  if (!os_crypt) {
    return false;
  }
  os_crypt->GetInstance(base::BindOnce(
      [](base::FilePath path, AgentHistoryList reply,
         scoped_refptr<os_crypt_async::Encryptor> encryptor) {
        HistoryTaskRunner()->PostTaskAndReplyWithResult(
            FROM_HERE, base::BindOnce(&ListHistory, path, std::move(encryptor)),
            std::move(reply));
      },
      profile.GetPath(), std::move(reply)));
  return true;
}

bool OpenAgentSavedTranscript(Profile& profile,
                              std::string session_id,
                              int after,
                              SavedTranscriptReply reply) {
  if (!profile.IsRegularProfile() || !IsProductionAgentEnabled() || !reply) {
    return false;
  }
  auto* os_crypt = g_browser_process->os_crypt_async();
  if (!os_crypt) {
    return false;
  }
  os_crypt->GetInstance(base::BindOnce(
      [](base::FilePath path, std::string session, int after,
         SavedTranscriptReply reply,
         scoped_refptr<os_crypt_async::Encryptor> encryptor) {
        HistoryTaskRunner()->PostTaskAndReplyWithResult(
            FROM_HERE,
            base::BindOnce(&ReadSavedChat, path, std::move(encryptor), session,
                           after),
            std::move(reply));
      },
      profile.GetPath(), std::move(session_id), after, std::move(reply)));
  return true;
}

bool SetAgentSessionArchived(Profile& profile,
                             std::string session_id,
                             bool archived,
                             base::OnceCallback<void(bool)> reply) {
  if (!profile.IsRegularProfile() || !IsProductionAgentEnabled() || !reply) {
    return false;
  }
  return HistoryTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&ArchiveHistorySession, profile.GetPath(),
                     std::move(session_id), archived),
      std::move(reply));
}

bool DeleteAgentSavedSessions(Profile& profile,
                              std::optional<std::string> session_id,
                              std::optional<std::string> space_id,
                              base::OnceCallback<void(bool)> reply) {
  if (!profile.IsRegularProfile() || !IsProductionAgentEnabled() || !reply) {
    return false;
  }
  const auto path = profile.GetPath();
  return HistoryTaskRunner()->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&DeleteHistoryRecords, path, std::move(session_id),
                     std::move(space_id)),
      base::BindOnce(
          [](base::FilePath path, base::OnceCallback<void(bool)> reply,
             std::optional<base::ListValue> deleted) {
            if (deleted && !deleted->empty()) {
              OnChatsDeleted(path, *deleted);
            }
            std::move(reply).Run(deleted.has_value());
          },
          path, std::move(reply)));
}

void SetAgentChatLook(BrowserWindowInterface& window, const ChatLook& look) {
  auto* session = WindowChat(window);
  if (auto* card = session ? session->chat_card() : nullptr) {
    card->SetLook(look);
  }
}

bool SetAgentChatBounds(BrowserWindowInterface& window,
                        const gfx::Rect& bounds) {
  auto* session = WindowChat(window);
  return session && session->SetChatBounds(window, bounds);
}

void StopAgentSession() {
  auto closing = std::exchange(Chats(), {});
}

void MaybeStartDevelopmentSession() {
  if (krypton::privacy::PrefName(krypton::privacy::Id::kAiAgent).empty()) {
    return;
  }
  if (auto* registry = krypton::privacy::GetRegistry()) {
    if (IsProductionAgentEnabled()) {
      KeepHistory();
    }
    OptInObserver() = registry->Observe(base::BindRepeating(&OnFeatureChanged));
  }
  // Production sessions are user-initiated. The development switch alone
  // creates a session at startup.
  if (!base::CommandLine::ForCurrentProcess()->HasSwitch(kDevelopmentSwitch) ||
      DevelopmentSession()) {
    return;
  }
  auto* collection = GlobalBrowserCollection::GetInstance();
  BrowserWindowInterface* first = nullptr;
  if (collection) {
    collection->ForEach([&first](BrowserWindowInterface* browser) {
      first = browser;
      return false;
    });
  }
  auto* tab = first ? first->GetActiveTabInterface() : nullptr;
  auto* contents = tab ? tab->GetContents() : nullptr;
  auto* profile = first ? first->GetProfile() : nullptr;
  auto* service = profile && profile->IsRegularProfile()
                      ? actor::ActorKeyedService::Get(profile)
                      : nullptr;
  LOG(INFO) << "Krypton Agent ActorKeyedService: "
            << (service ? "available" : "unavailable");
  if (!service || !contents ||
      !contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    LOG(WARNING) << "Krypton Agent development pipe needs an HTTP or HTTPS tab "
                    "at startup";
    return;
  }
  DevelopmentSession() = std::make_unique<AgentSession>(*first, *service);
  DevelopmentSession()->StartDevelopment(*tab);
}

void StopDevelopmentSession() {
  OptInObserver() = {};
  StopHistoryMaintenance();
  StopAgentSession();
  StopPrograms();
  DevelopmentSession().reset();
}

}  // namespace krypton_agent
