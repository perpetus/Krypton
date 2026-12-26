// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/inbox_previews.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/krypton_ui/inbox_prefs.h"
#include "chrome/browser/ui/krypton_ui/system_energy_saver.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "krypton_ui/abi.h"
#include "net/base/isolation_info.h"
#include "net/base/load_flags.h"
#include "net/cookies/site_for_cookies.h"
#include "net/http/http_response_headers.h"
#include "net/http/http_status_code.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace krypton_ui {
namespace {

constexpr char kServiceKey = 0;
constexpr auto kTimeout = base::Seconds(15);
constexpr auto kRefreshInterval = base::Minutes(1);
// A refresh that follows a hover this closely has nothing new to show.
constexpr auto kTimerMinimumAge = base::Seconds(45);
constexpr char kSignInHost[] = "accounts.google.com";

constexpr net::NetworkTrafficAnnotationTag kAnnotation =
    net::DefineNetworkTrafficAnnotation("krypton_inbox_previews", R"(
      semantics {
        sender: "Krypton Inbox Previews"
        description:
          "Reads the unread mail feed of a Gmail account that is open in a "
          "pinned tab or favorite, to show senders, subjects and the unread "
          "count when the user points at that tab. Nothing is requested until "
          "the user turns inbox previews on."
        trigger:
          "The user turns inbox previews on, points at a Gmail pinned tab or "
          "favorite, or refreshes its preview. While such a tab exists and a "
          "window is visible, also once a minute, except on metered "
          "connections and while Windows energy saver is on."
        data:
          "The position of the signed-in account, 0 to 4. The request carries "
          "the Gmail cookies of the tab's own profile and container."
        destination: GOOGLE_OWNED_SERVICE
      }
      policy {
        cookies_allowed: YES
        cookies_store: "The tab's own profile and container"
        setting:
          "Settings, Appearance, Tab previews, inbox previews. Off until the "
          "user accepts the offer shown in a tab preview."
        policy_exception_justification:
          "An optional feature that is off by default."
      })");

content::StoragePartition* Partition(Profile& profile,
                                     const std::string& container) {
  if (container.empty()) {
    return profile.GetDefaultStoragePartition();
  }
  return profile.GetStoragePartition(content::StoragePartitionConfig::Create(
      &profile, containers::kContainersStoragePartitionDomain, container,
      /*in_memory=*/false));
}

std::string PrefKey(const InboxKey& key) {
  return base::StrCat({key.container, "|", key.scope});
}

}  // namespace

InboxPreviews::Mailbox::Mailbox() = default;
InboxPreviews::Mailbox::~Mailbox() = default;
InboxPreviews::Session::Session() = default;
InboxPreviews::Session::~Session() = default;

InboxPreviews& InboxPreviews::Get(Profile& profile) {
  if (!profile.GetUserData(&kServiceKey)) {
    profile.SetUserData(&kServiceKey, std::make_unique<InboxPreviews>(profile));
  }
  return *static_cast<InboxPreviews*>(profile.GetUserData(&kServiceKey));
}

InboxPreviews::InboxPreviews(Profile& profile) : profile_(profile) {
  profile_->AddObserver(this);
  prefs_.Init(profile_->GetPrefs());
  for (const char* pref :
       {kInboxPreviewsEnabledPref, kInboxPreviewsPromptedPref}) {
    prefs_.Add(pref, base::BindRepeating(&InboxPreviews::OnPrefsChanged,
                                         weak_factory_.GetWeakPtr()));
  }
  active_ = InboxPreviewsActive(*profile_->GetPrefs());
  if (BatterySaver::HasInstance()) {
    battery_saver_.Observe(BatterySaver::GetInstance());
  }
}

InboxPreviews::~InboxPreviews() {
  if (!shutdown_) {
    profile_->RemoveObserver(this);
  }
  ObserveCost(false);
}

void InboxPreviews::OnProfileWillBeDestroyed(Profile*) {
  shutdown_ = true;
  active_ = false;
  Reset();
  timer_.Stop();
  battery_saver_.Reset();
  ObserveCost(false);
  prefs_.RemoveAll();
  weak_factory_.InvalidateWeakPtrs();
  profile_->RemoveObserver(this);
}

void InboxPreviews::OnBatterySaverModeManagerDestroyed() {
  battery_saver_.Reset();
}

#if BUILDFLAG(IS_WIN)
void InboxPreviews::OnWindowsEnergySaverChanged(bool) {
  Schedule(/*notify=*/false);
}
#endif

void InboxPreviews::OnConnectionCostChanged(NetworkCost::ConnectionCost) {
  Schedule(/*notify=*/false);
}

void InboxPreviews::AddClient(Client& client) {
  clients_.AddObserver(&client);
  Schedule(/*notify=*/false);
}

void InboxPreviews::RemoveClient(Client& client) {
  clients_.RemoveObserver(&client);
  Schedule(/*notify=*/false);
}

void InboxPreviews::WindowVisibilityChecked(bool visible) {
  if (active_ && visible != timer_.IsRunning()) {
    Schedule(/*notify=*/false);
  }
}

void InboxPreviews::OnPrefsChanged() {
  const bool active = InboxPreviewsActive(*profile_->GetPrefs());
  if (std::exchange(active_, active) != active) {
    if (active) {
      for (const auto& key : Inboxes()) {
        Refresh(key, /*force=*/false);
      }
    } else {
      Reset();
    }
  }
  Schedule(/*notify=*/true);
}

void InboxPreviews::Reset() {
  // Destroying a mailbox cancels its request.
  sessions_.clear();
  unsaved_slots_.clear();
}

void InboxPreviews::Schedule(bool notify) {
  notify_ |= notify;
  if (shutdown_ || std::exchange(scheduled_, true)) {
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&InboxPreviews::Update, weak_factory_.GetWeakPtr()));
}

void InboxPreviews::Update() {
  scheduled_ = false;
  ForgetClosedInboxes();
  UpdateTimer();
  if (std::exchange(notify_, false)) {
    for (auto& client : clients_) {
      client.OnInboxesChanged();
    }
  }
}

std::set<InboxKey> InboxPreviews::Inboxes() const {
  std::set<InboxKey> inboxes;
  for (const auto& client : clients_) {
    client.CollectInboxes(inboxes);
  }
  return inboxes;
}

void InboxPreviews::ForgetClosedInboxes() {
  if (sessions_.empty() && unsaved_slots_.empty()) {
    return;
  }
  const auto inboxes = Inboxes();
  std::erase_if(sessions_, [&](const auto& session) {
    return std::ranges::none_of(inboxes, [&](const InboxKey& key) {
      return key.container == session.first;
    });
  });
  std::erase_if(unsaved_slots_, [&](const auto& choice) {
    return !inboxes.contains(choice.first);
  });
}

void InboxPreviews::UpdateTimer() {
  bool visible = false;
  for (const auto& client : clients_) {
    visible |= client.IsInboxWindowVisible();
  }
  const bool wanted =
      active_ && !shutdown_ && visible && !Inboxes().empty();
  ObserveCost(wanted);
  const bool paused =
      wanted && (NetworkCost::GetConnectionCost() ==
                     NetworkCost::CONNECTION_COST_METERED ||
                 (battery_saver_.IsObserving() &&
                  IsSystemEnergySaverActive(*battery_saver_.GetSource())));
  if (!wanted || paused) {
    timer_.Stop();
  } else if (!timer_.IsRunning()) {
    timer_.Start(FROM_HERE, kRefreshInterval, this, &InboxPreviews::OnTimer);
  }
}

void InboxPreviews::OnTimer() {
  // A window can become hidden without telling its client.
  UpdateTimer();
  if (!timer_.IsRunning()) {
    return;
  }
  for (const auto& key : Inboxes()) {
    RefreshOlderThan(key, kTimerMinimumAge);
  }
}

void InboxPreviews::ObserveCost(bool observe) {
  if (std::exchange(observing_cost_, observe) == observe) {
    return;
  }
  if (observe) {
    NetworkCost::AddConnectionCostObserver(this);
  } else {
    NetworkCost::RemoveConnectionCostObserver(this);
  }
}

std::optional<int> InboxPreviews::ChosenSlot(const InboxKey& key) const {
  if (const auto found = unsaved_slots_.find(key);
      found != unsaved_slots_.end()) {
    return found->second;
  }
  return InboxScopeSlot(key.scope) ? profile_->GetPrefs()
                                         ->GetDict(kInboxAccountsPref)
                                         .FindInt(PrefKey(key))
                                   : std::nullopt;
}

void InboxPreviews::RememberSlot(const InboxKey& key, int slot) {
  const auto own_slot = InboxScopeSlot(key.scope);
  if (!own_slot) {
    unsaved_slots_.insert_or_assign(key, slot);
    return;
  }
  ScopedDictPrefUpdate update(profile_->GetPrefs(), kInboxAccountsPref);
  if (*own_slot == slot) {
    update->Remove(PrefKey(key));
  } else {
    update->Set(PrefKey(key), slot);
  }
}

const InboxAccount* InboxPreviews::FindAccount(
    const std::vector<InboxAccount>& accounts,
    const InboxKey& key) const {
  auto slot = ChosenSlot(key);
  if (!slot) {
    slot = InboxScopeSlot(key.scope);
  }
  const auto found =
      std::ranges::find_if(accounts, [&](const InboxAccount& account) {
        return slot ? account.slot == *slot : account.email == key.scope;
      });
  return found == accounts.end() ? nullptr : &*found;
}

InboxPreviews::View InboxPreviews::GetView(const InboxKey& key) const {
  View view;
  view.slot = InboxScopeSlot(key.scope).value_or(0);
  if (!active_) {
    view.status = KR_INBOX_STATUS_OFFER;
    return view;
  }
  view.status = KR_INBOX_STATUS_LOADING;
  const auto entry = sessions_.find(key.container);
  if (entry == sessions_.end()) {
    return view;
  }
  const auto& session = entry->second;
  // The first lookup's results are shown as they arrive.
  const auto& accounts =
      session.accounts.empty() ? session.found : session.accounts;
  const auto* account = FindAccount(accounts, key);
  if (!account && !session.accounts.empty()) {
    account = &session.accounts.front();
  }
  if (!account) {
    if (!session.looking_up && session.lookup == Result::kSignIn) {
      view.status = KR_INBOX_STATUS_SIGN_IN;
    } else if (!session.looking_up && session.lookup == Result::kFailed) {
      view.status = KR_INBOX_STATUS_FAILED;
    }
    return view;
  }
  view.slot = account->slot;
  const auto mailbox = session.mailboxes.find(account->slot);
  if (mailbox == session.mailboxes.end() ||
      mailbox->second.result == Result::kNone) {
    return view;
  }
  if (mailbox->second.result == Result::kSignIn) {
    view.status = KR_INBOX_STATUS_SIGN_IN;
    return view;
  }
  view.accounts = &accounts;
  if (!mailbox->second.updated.is_null()) {
    view.feed = &mailbox->second.feed;
    view.updated = mailbox->second.updated;
  }
  if (mailbox->second.result == Result::kGood) {
    view.status = KR_INBOX_STATUS_READY;
  } else if (view.feed || !mailbox->second.request) {
    view.status = KR_INBOX_STATUS_FAILED;
  }
  return view;
}

bool InboxPreviews::UseAccount(const InboxKey& key, int slot) {
  const auto entry = sessions_.find(key.container);
  if (!active_ || entry == sessions_.end()) {
    return false;
  }
  const auto& session = entry->second;
  if (!std::ranges::contains(
          session.accounts.empty() ? session.found : session.accounts, slot,
          &InboxAccount::slot)) {
    return false;
  }
  RememberSlot(key, slot);
  Refresh(key, /*force=*/true);
  Schedule(/*notify=*/true);
  return true;
}

void InboxPreviews::Refresh(const InboxKey& key, bool force) {
  RefreshOlderThan(key, force ? base::TimeDelta() : kRefreshInterval);
}

void InboxPreviews::RefreshOlderThan(const InboxKey& key, base::TimeDelta age) {
  if (!active_ || shutdown_) {
    return;
  }
  auto& session = sessions_[key.container];
  if (session.looking_up) {
    return;  // This reads every account.
  }
  const auto now = base::TimeTicks::Now();
  const auto* account = FindAccount(session.accounts, key);
  // An account that is missing may have signed in since the last lookup.
  if (session.lookup != Result::kGood ||
      (!account && now - session.looked_up >= age)) {
    StartLookup(key.container);
    return;
  }
  const int slot = (account ? account : &session.accounts.front())->slot;
  const auto& mailbox = session.mailboxes[slot];
  if (mailbox.request ||
      (mailbox.result == Result::kGood && now - mailbox.finished < age)) {
    return;
  }
  Fetch(key.container, slot);
}

void InboxPreviews::StartLookup(const std::string& container) {
  auto& session = sessions_[container];
  session.found.clear();
  session.looking_up = 0;
  if (!session.mailboxes[0].request) {
    Fetch(container, 0);
  }
}

void InboxPreviews::ContinueLookup(const std::string& container,
                                   Session& session) {
  const int slot = *session.looking_up;
  const auto& mailbox = session.mailboxes.at(slot);
  const auto result = mailbox.result;
  const auto& email = mailbox.feed.email;
  if (result == Result::kGood && (slot == 0 || !email.empty()) &&
      !std::ranges::contains(session.found, email, &InboxAccount::email)) {
    session.found.push_back({slot, email});
    if (!email.empty() && slot + 1 < kMaxInboxSlots) {
      session.looking_up = slot + 1;
      if (!session.mailboxes[slot + 1].request) {
        Fetch(container, slot + 1);
      }
      return;
    }
  }
  session.looking_up.reset();
  session.looked_up = base::TimeTicks::Now();
  auto found = std::exchange(session.found, {});
  if (found.empty()) {
    session.lookup = result;
    if (result == Result::kSignIn) {
      session.accounts.clear();
      session.mailboxes.clear();
    }
    return;
  }
  session.lookup = Result::kGood;
  if (result == Result::kFailed) {
    // Accounts already known are only out of reach for now.
    std::ranges::copy_if(
        session.accounts, std::back_inserter(found),
        [slot](const InboxAccount& account) { return account.slot >= slot; });
  }
  session.accounts = std::move(found);
  std::erase_if(session.mailboxes, [&](const auto& entry) {
    return !std::ranges::contains(session.accounts, entry.first,
                                  &InboxAccount::slot);
  });
}

void InboxPreviews::Fetch(const std::string& container, int slot) {
  auto& mailbox = sessions_[container].mailboxes[slot];
  const uint64_t request = mailbox.request = ++next_request_;
  const auto url = InboxFeedUrl(slot);
  const auto origin = url::Origin::Create(url);
  // The site's own first-party request, under the normal cookie policy of the
  // tab's partition. Cookies are never read or copied here.
  auto resource = std::make_unique<network::ResourceRequest>();
  resource->url = url;
  resource->method = "GET";
  resource->mode = network::mojom::RequestMode::kSameOrigin;
  resource->credentials_mode = network::mojom::CredentialsMode::kInclude;
  resource->site_for_cookies = net::SiteForCookies::FromUrl(url);
  resource->request_initiator = origin;
  resource->trusted_params.emplace();
  resource->trusted_params->isolation_info =
      net::IsolationInfo::CreateForInternalRequest(origin);
  resource->load_flags = net::LOAD_DISABLE_CACHE;
  // A signed-out feed can answer with an HTTP sign-in challenge.
  resource->do_not_prompt_for_login = true;
  resource->headers.SetHeader("Accept", "application/atom+xml,text/xml");
  mailbox.loader =
      network::SimpleURLLoader::Create(std::move(resource), kAnnotation);
  mailbox.loader->SetAllowHttpErrorResults(true);
  mailbox.loader->SetTimeoutDuration(kTimeout);
  mailbox.loader->SetOnRedirectCallback(
      base::BindRepeating(&InboxPreviews::OnRedirect,
                          weak_factory_.GetWeakPtr(), container, slot, request));
  mailbox.loader->DownloadToString(
      Partition(*profile_, container)
          ->GetURLLoaderFactoryForBrowserProcess()
          .get(),
      base::BindOnce(&InboxPreviews::OnDownloaded, weak_factory_.GetWeakPtr(),
                     container, slot, request),
      kMaxInboxResponseBytes);
  Schedule(/*notify=*/true);
}

InboxPreviews::Mailbox* InboxPreviews::FindRequest(
    const std::string& container,
    int slot,
    uint64_t request) {
  const auto session = sessions_.find(container);
  if (session == sessions_.end()) {
    return nullptr;
  }
  const auto mailbox = session->second.mailboxes.find(slot);
  return mailbox != session->second.mailboxes.end() &&
                 mailbox->second.request == request
             ? &mailbox->second
             : nullptr;
}

void InboxPreviews::OnRedirect(const std::string& container,
                               int slot,
                               uint64_t request,
                               const GURL&,
                               const net::RedirectInfo& redirect,
                               const network::mojom::URLResponseHead&,
                               std::vector<std::string>*) {
  const auto& target = redirect.new_url;
  if (IsInboxUrl(target) && !target.has_username() && !target.has_password()) {
    return;
  }
  // Finishing deletes the loader, which SimpleURLLoader permits here, so a
  // request with cookies never reaches another origin.
  Finish(container, slot, request,
         target.SchemeIs("https") && target.host() == kSignInHost
             ? Result::kSignIn
             : Result::kFailed);
}

void InboxPreviews::OnDownloaded(const std::string& container,
                                 int slot,
                                 uint64_t request,
                                 std::optional<std::string> body) {
  auto* mailbox = FindRequest(container, slot, request);
  if (!mailbox) {
    return;
  }
  const auto* head = mailbox->loader->ResponseInfo();
  const int status =
      head && head->headers ? head->headers->response_code() : 0;
  const bool own_page = IsInboxUrl(mailbox->loader->GetFinalURL());
  mailbox->loader.reset();
  if (status == net::HTTP_UNAUTHORIZED || status == net::HTTP_FORBIDDEN) {
    Finish(container, slot, request, Result::kSignIn);
    return;
  }
  if (status != net::HTTP_OK || !own_page || !body) {
    Finish(container, slot, request, Result::kFailed);
    return;
  }
  data_decoder::DataDecoder::ParseXmlIsolated(
      *body, data_decoder::mojom::XmlParser::WhitespaceBehavior::kIgnore,
      base::BindOnce(&InboxPreviews::OnXml, weak_factory_.GetWeakPtr(),
                     container, slot, request));
}

void InboxPreviews::OnXml(const std::string& container,
                          int slot,
                          uint64_t request,
                          data_decoder::DataDecoder::ValueOrError tree) {
  if (!FindRequest(container, slot, request)) {
    return;
  }
  if (!tree.has_value()) {
    // The parser's message can quote the mail, so it is not kept.
    Finish(container, slot, request, Result::kFailed);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&ParseInboxFeed, std::move(*tree)),
      base::BindOnce(&InboxPreviews::OnFeed, weak_factory_.GetWeakPtr(),
                     container, slot, request));
}

void InboxPreviews::OnFeed(const std::string& container,
                           int slot,
                           uint64_t request,
                           std::optional<InboxFeed> feed) {
  const auto result = feed ? Result::kGood : Result::kFailed;
  Finish(container, slot, request, result, std::move(feed));
}

void InboxPreviews::Finish(const std::string& container,
                           int slot,
                           uint64_t request,
                           Result result,
                           std::optional<InboxFeed> feed) {
  auto* mailbox = FindRequest(container, slot, request);
  if (!mailbox) {
    return;
  }
  mailbox->request = 0;
  mailbox->loader.reset();
  mailbox->result = result;
  mailbox->finished = base::TimeTicks::Now();
  if (feed) {
    mailbox->feed = std::move(*feed);
    mailbox->updated = base::Time::Now();
  } else if (result == Result::kSignIn) {
    mailbox->feed = {};
    mailbox->updated = {};
  }
  auto& session = sessions_.at(container);
  if (session.looking_up == slot) {
    ContinueLookup(container, session);
  } else if (result == Result::kSignIn) {
    session.lookup = Result::kNone;  // The next refresh looks them up again.
  }
  Schedule(/*notify=*/true);
}

}  // namespace krypton_ui
