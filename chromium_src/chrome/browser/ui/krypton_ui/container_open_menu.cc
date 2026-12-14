// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/container_open_menu.h"

#include <optional>
#include <utility>
#include <vector>

#include "base/containers/flat_set.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "brave/browser/containers/container_specifier_utils.h"
#include "brave/browser/containers/containers_service_factory.h"
#include "brave/browser/ui/containers/containers_menu_model.h"
#include "brave/components/containers/content/browser/storage_partition_utils.h"
#include "brave/components/containers/core/browser/containers_service.h"
#include "brave/components/containers/core/browser/prefs.h"
#include "brave/components/containers/core/mojom/containers.mojom.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/container_commands.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"

namespace krypton_ui {
namespace {

containers::ContainersService* MenuService(BrowserWindowInterface& browser) {
  if (browser.GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !browser.GetWindow() || browser.IsDeleteScheduled() ||
      browser.GetProfile()->IsOffTheRecord()) {
    return nullptr;
  }
  auto* service = ContainersServiceFactory::GetForProfile(browser.GetProfile());
  return service && service->ShouldShowContainerControls() ? service : nullptr;
}

class OpenMenu final : public ContainerOpenMenu,
                       public containers::ContainersMenuModel::Delegate {
 public:
  OpenMenu(BrowserWindowInterface& browser,
           const containers::ContainersService& service,
           std::vector<content::OpenURLParams> targets,
           base::span<content::WebContents* const> sources,
           float scale,
           base::RepeatingCallback<bool()> can_open)
      : browser_(browser.GetWeakPtr()),
        targets_(std::move(targets)),
        scale_(scale),
        can_open_(std::move(can_open)) {
    for (auto* source : sources) {
      auto id = containers::GetContainerIdForWebContents(source);
      if (!id.empty()) {
        current_ids_.insert(std::move(id));
      }
    }
    model_ = std::make_unique<containers::ContainersMenuModel>(*this, service);
    if (!ManageContainerSettings(browser, /*open=*/false)) {
      if (auto item = model_->GetIndexOfCommandId(kManageContainers)) {
        model_->RemoveItemAt(*item);
      }
    }
  }

  ui::SimpleMenuModel* model() override { return model_.get(); }

 private:
  void OnContainerSelected(
      const containers::mojom::ContainerPtr& container) override {
    Open(container->id, /*temporary=*/false);
  }
  void OnNoContainerSelected() override { Open({}, /*temporary=*/false); }
  void OnNewTemporaryContainerSelected() override {
    Open({}, /*temporary=*/true);
  }
  base::flat_set<std::string> GetCurrentContainerIds() override {
    return current_ids_;
  }
  void OpenContainerSettings() override {
    if (browser_ && MenuService(*browser_)) {
      ManageContainerSettings(*browser_, /*open=*/true);
    }
  }
  float GetScaleFactor() override { return scale_; }

  void Open(std::string id, bool temporary) {
    if (!browser_ || (can_open_ && !can_open_.Run())) {
      return;
    }
    auto* service = MenuService(*browser_);
    if (!service) {
      return;
    }
    Profile* profile = browser_->GetProfile();
    if (temporary) {
      id = service->CreateAndPersistTemporaryContainer()->id;
    } else if (!id.empty() && !current_ids_.contains(id) &&
               !containers::GetContainerFromPrefs(*profile->GetPrefs(), id)) {
      return;
    }
    // An explicit default partition suppresses inheritance from the source.
    auto partition =
        id.empty()
            ? std::optional(
                  content::StoragePartitionConfig::CreateDefault(profile))
            : containers::GetStoragePartitionConfigForContainerSpecifier(
                  profile, containers::ContainerId(id));
    if (!partition) {
      return;
    }

    // Navigation may synchronously retire the active menu.
    const auto browser = browser_;
    const auto targets = targets_;
    for (const auto& target : targets) {
      if (!browser || !browser->GetWindow() || browser->IsDeleteScheduled()) {
        return;
      }
      NavigateParams params(browser.get(), target.url, target.transition);
      params.FillNavigateParamsFromOpenURLParams(target);
      params.storage_partition_config = *partition;
      params.web_app_navigation_data.emplace();
      params.web_app_navigation_data->SetNavigationCapturingForceOff(true);
      Navigate(&params);
    }
  }

  const base::WeakPtr<BrowserWindowInterface> browser_;
  const std::vector<content::OpenURLParams> targets_;
  const float scale_;
  const base::RepeatingCallback<bool()> can_open_;
  base::flat_set<std::string> current_ids_;
  std::unique_ptr<containers::ContainersMenuModel> model_;
};

}  // namespace

std::unique_ptr<ContainerOpenMenu> ContainerOpenMenu::ForTabs(
    BrowserWindowInterface& browser,
    base::span<content::WebContents* const> tabs,
    float scale) {
  const auto* service = MenuService(browser);
  if (!service) {
    return nullptr;
  }
  std::vector<content::OpenURLParams> targets;
  for (const auto* tab : tabs) {
    const auto& url = tab->GetLastCommittedURL();
    if (url.SchemeIsHTTPOrHTTPS()) {
      targets.push_back(content::OpenURLParams::CreateBrowserInitiated(
          url, WindowOpenDisposition::kNewForegroundTab,
          ui::PAGE_TRANSITION_LINK, {}, /*started_from_context_menu=*/true));
    }
  }
  return targets.empty()
             ? nullptr
             : std::make_unique<OpenMenu>(browser, *service, std::move(targets),
                                          tabs, scale, base::NullCallback());
}

std::unique_ptr<ContainerOpenMenu> ContainerOpenMenu::ForLink(
    BrowserWindowInterface& browser,
    content::OpenURLParams params,
    content::WebContents* source,
    float scale,
    base::RepeatingCallback<bool()> can_open) {
  const auto* service = MenuService(browser);
  if (!service || !params.url.SchemeIsHTTPOrHTTPS()) {
    return nullptr;
  }
  return std::make_unique<OpenMenu>(
      browser, *service, std::vector{std::move(params)},
      base::span_from_ref(source), scale, std::move(can_open));
}

}  // namespace krypton_ui
