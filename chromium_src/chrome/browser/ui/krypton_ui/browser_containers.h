// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_CONTAINERS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_CONTAINERS_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/containers/flat_map.h"
#include "base/files/file_path.h"
#include "base/functional/callback_forward.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/storage_partition_config.h"
#include "krypton_ui/abi/core/types.h"

struct KrBrowser;
struct KrContainerEdit;
struct NavigateParams;
class Profile;
namespace tabs {
class TabInterface;
}

namespace krypton_ui {
class BrowserAdapter;

class BrowserContainers {
 public:
  explicit BrowserContainers(BrowserAdapter& owner);
  ~BrowserContainers();

  static void Bind(KrBrowser& host);
  static std::optional<content::StoragePartitionConfig> SpacePartition(
      const NavigateParams& params);
  void Start();
  void PublishTab(tabs::TabInterface& tab);
  void RemoveTab(KrTabId tab);
  void SpaceProfilesPublished();
  [[nodiscard]] bool CanUseDraftContainer(std::string_view id) const;
  // Makes the tab that `open` opens use the container chosen for it. The choice
  // ends here, even if there is nothing to open.
  [[nodiscard]] base::OnceClosure InChosenContainer(base::OnceClosure open);

 private:
  struct ProfileState;

  bool CanPublish() const;
  std::optional<base::FilePath> ProfilePath(KrProfileId id) const;
  std::optional<base::FilePath> SpacePath(KrSpaceId space) const;
  Profile* LoadedProfile(const base::FilePath& path) const;
  ProfileState& Observe(Profile& profile);
  void RemoveProfile(KrProfileId id);
  KrResult RequestCatalog(KrProfileId id);
  void PublishRequestedCatalog(KrProfileId id, Profile* profile);
  void PublishCatalogChange(ProfileState& state, bool snapshot);
  KrResult Edit(const KrContainerEdit* edit);
  KrResult RequestSpaceDefault(KrSpaceId space);
  KrResult SetSpaceDefault(KrSpaceId space, KrProfileId profile, KrStr id);
  void PublishSpaceDefaults();
  void PublishSpaceDefault(KrSpaceId space,
                           const base::FilePath& path,
                           bool force);
  // Whether a new tab of the current Space can open in the container `id`, or
  // in none if it's empty.
  KrResult CheckNewTab(KrSpaceId space, KrProfileId profile, KrStr id) const;
  KrResult NewTab(KrSpaceId space, KrProfileId profile, KrStr id);
  void OpenTab(KrSpaceId space, base::FilePath path, std::string id);

  const raw_ref<BrowserAdapter> owner_;
  PrefChangeRegistrar workspace_prefs_;
  base::flat_map<KrProfileId, std::unique_ptr<ProfileState>> profiles_;
  base::flat_map<KrTabId, std::string> tabs_;
  base::flat_map<std::string, size_t> live_containers_;
  base::flat_map<KrSpaceId, KrProfileId> published_space_profiles_;
  base::flat_map<KrSpaceId, std::pair<KrProfileId, std::string>> defaults_;
  // The user's choice for the next tab, and the one in force while it opens.
  // Empty text is a tab without a container.
  std::optional<std::string> next_tab_;
  std::optional<std::string> opening_tab_;
  base::WeakPtrFactory<BrowserContainers> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_CONTAINERS_H_
