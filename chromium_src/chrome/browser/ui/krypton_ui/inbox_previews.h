// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_INBOX_PREVIEWS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_INBOX_PREVIEWS_H_

#include <compare>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/scoped_observation.h"
#include "base/supports_user_data.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "chrome/browser/performance_manager/public/user_tuning/battery_saver_mode_manager.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/krypton_ui/inbox_feed.h"
#include "components/prefs/pref_change_registrar.h"
#include "net/base/network_change_notifier.h"
#include "services/data_decoder/public/cpp/data_decoder.h"

class GURL;
class Profile;
namespace net {
struct RedirectInfo;
}
namespace network {
class SimpleURLLoader;
namespace mojom {
class URLResponseHead;
}
}  // namespace network

namespace krypton_ui {

// Whose mail a tab shows: its container (empty for none) and the account its
// address names.
struct InboxKey {
  std::string container;
  std::string scope;
  auto operator<=>(const InboxKey&) const = default;
};

struct InboxAccount {
  int slot = 0;
  std::string email;
};

// Reads unread mail for the profile's inbox tabs, once for all its windows.
// Messages and addresses exist only in this object's memory. They are dropped
// when the feature is turned off and when their last tab closes, and never
// reach preferences, logs or traces.
class InboxPreviews final
    : public base::SupportsUserData::Data,
      public ProfileObserver,
      public performance_manager::user_tuning::BatterySaverModeManager::
          Observer,
      public net::NetworkChangeNotifier::ConnectionCostObserver {
 public:
  // One browser window.
  class Client : public base::CheckedObserver {
   public:
    // Anything about any inbox may have changed.
    virtual void OnInboxesChanged() = 0;
    [[nodiscard]] virtual bool IsInboxWindowVisible() const = 0;
    virtual void CollectInboxes(std::set<InboxKey>& inboxes) const = 0;
  };

  // Pointers are valid until the service is used again.
  struct View {
    uint32_t status = 0;  // KrInboxStatus
    raw_ptr<const InboxFeed> feed = nullptr;
    raw_ptr<const std::vector<InboxAccount>> accounts = nullptr;
    int slot = 0;
    base::Time updated;
  };

  static InboxPreviews& Get(Profile& profile);
  explicit InboxPreviews(Profile& profile);
  ~InboxPreviews() override;

  void AddClient(Client& client);
  void RemoveClient(Client& client);
  // A client's inboxes changed.
  void InboxesChanged() { Schedule(/*notify=*/false); }
  // Cheap enough for every window notification.
  void WindowVisibilityChecked(bool visible);

  [[nodiscard]] bool active() const { return active_; }
  [[nodiscard]] View GetView(const InboxKey& key) const;
  // Reads the inbox unless its result is recent. `force` always reads it.
  void Refresh(const InboxKey& key, bool force);
  // False when `slot` is not one of the known accounts.
  [[nodiscard]] bool UseAccount(const InboxKey& key, int slot);

 private:
  using BatterySaver =
      performance_manager::user_tuning::BatterySaverModeManager;
  using NetworkCost = net::NetworkChangeNotifier;
  enum class Result { kNone, kGood, kSignIn, kFailed };

  // One account of one container.
  struct Mailbox {
    Mailbox();
    ~Mailbox();
    InboxFeed feed;
    Result result = Result::kNone;
    base::Time updated;
    base::TimeTicks finished;
    std::unique_ptr<network::SimpleURLLoader> loader;
    uint64_t request = 0;  // Nonzero from sending until its result is parsed.
  };
  // One container's session with the site.
  struct Session {
    Session();
    ~Session();
    std::map<int, Mailbox> mailboxes;
    std::vector<InboxAccount> accounts;
    // The accounts are looked up one position at a time. Each step's result
    // is also that account's mail.
    std::optional<int> looking_up;
    std::vector<InboxAccount> found;
    Result lookup = Result::kNone;
    base::TimeTicks looked_up;
  };

  void OnProfileWillBeDestroyed(Profile* profile) override;
  void OnBatterySaverModeManagerDestroyed() override;
#if BUILDFLAG(IS_WIN)
  void OnWindowsEnergySaverChanged(bool active) override;
#endif
  void OnConnectionCostChanged(NetworkCost::ConnectionCost cost) override;

  void OnPrefsChanged();
  void Reset();
  // Follows a group of changes once, outside the calls that made them.
  void Schedule(bool notify);
  void Update();
  [[nodiscard]] std::set<InboxKey> Inboxes() const;
  void ForgetClosedInboxes();
  void UpdateTimer();
  void OnTimer();
  void ObserveCost(bool observe);

  [[nodiscard]] std::optional<int> ChosenSlot(const InboxKey& key) const;
  void RememberSlot(const InboxKey& key, int slot);
  [[nodiscard]] const InboxAccount* FindAccount(
      const std::vector<InboxAccount>& accounts,
      const InboxKey& key) const;

  void RefreshOlderThan(const InboxKey& key, base::TimeDelta age);
  void StartLookup(const std::string& container);
  void ContinueLookup(const std::string& container, Session& session);
  void Fetch(const std::string& container, int slot);
  void OnRedirect(const std::string& container,
                  int slot,
                  uint64_t request,
                  const GURL& url_before_redirect,
                  const net::RedirectInfo& redirect,
                  const network::mojom::URLResponseHead& head,
                  std::vector<std::string>* removed_headers);
  void OnDownloaded(const std::string& container,
                    int slot,
                    uint64_t request,
                    std::optional<std::string> body);
  void OnXml(const std::string& container,
             int slot,
             uint64_t request,
             data_decoder::DataDecoder::ValueOrError tree);
  void OnFeed(const std::string& container,
              int slot,
              uint64_t request,
              std::optional<InboxFeed> feed);
  void Finish(const std::string& container,
              int slot,
              uint64_t request,
              Result result,
              std::optional<InboxFeed> feed = std::nullopt);
  // Null when `request` was replaced or canceled.
  [[nodiscard]] Mailbox* FindRequest(const std::string& container,
                                     int slot,
                                     uint64_t request);

  const raw_ref<Profile> profile_;
  PrefChangeRegistrar prefs_;
  base::ObserverList<Client> clients_;
  std::map<std::string, Session> sessions_;
  // Choices for tabs whose address names an account by email address. Those
  // are not saved, because an address must not reach the disk.
  std::map<InboxKey, int> unsaved_slots_;
  base::RepeatingTimer timer_;
  base::ScopedObservation<BatterySaver, BatterySaver::Observer> battery_saver_{
      this};
  uint64_t next_request_ = 0;
  bool active_ = false;
  bool observing_cost_ = false;
  bool scheduled_ = false;
  bool notify_ = false;
  bool shutdown_ = false;
  base::WeakPtrFactory<InboxPreviews> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_INBOX_PREVIEWS_H_
