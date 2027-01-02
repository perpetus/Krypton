// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"

#include "base/functional/bind.h"
#include "chrome/browser/ui/krypton_ui/agent_panel.h"
#include "chrome/browser/ui/krypton_ui/browser_services.h"
#include "chrome/browser/ui/krypton_ui/local_model_settings.h"
#include "chrome/browser/ui/krypton_ui/native_images.h"
#include "chrome/browser/ui/krypton_ui/native_location_bar.h"
#include "chrome/browser/ui/krypton_ui/site_permissions.h"
#include "chrome/browser/ui/krypton_ui/sync/sync_page.h"
#include "chrome/browser/ui/krypton_ui/sync_buildflags.h"

namespace krypton_ui {

bool BrowserAdapter::ShowOnboarding() {
  return browser_services_ && browser_services_->ShowOnboarding(false);
}

void BrowserAdapter::BindBrowserServices(KrBrowser& host) {
  site_permissions_ = std::make_unique<SitePermissions>(*browser_, session_);
  // set_site_permission and reset_site_permissions stay unset: the browser's
  // Site settings page edits permissions.
  host.site_permissions_visibility_changed = [](void* self, KrStr origin,
                                                bool visible) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (visible && owner.site_permissions_)
      owner.site_permissions_->OpenSettings(
          origin.data ? std::string(origin.data, origin.size) : std::string{});
  };
  host.permission_prompt_response = [](void* self, uint64_t request,
                                       uint32_t decision) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (owner.site_permissions_)
      owner.site_permissions_->Respond(request, decision);
  };
  browser_services_ = std::make_unique<BrowserServices>(
      *browser_, session_,
      base::BindRepeating(
          [](base::WeakPtr<BrowserAdapter> owner, const ui::ImageModel& image)
              -> base::expected<KrImageId, std::string> {
            if (!owner) {
              return base::unexpected("The browser window is closed.");
            }
            return owner->AcquireImage(image);
          },
          weak_factory_.GetWeakPtr()),
      base::BindRepeating(&NativeImages::Release, images_.GetWeakPtr()),
      base::BindRepeating(
          [](base::WeakPtr<BrowserAdapter> owner) {
            if (owner) {
              owner->location_->SearchAgain();
            }
          },
          weak_factory_.GetWeakPtr()));
  host.address_state_changed = [](void* self,
                                  const KrAddressState* state) noexcept {
    if (!state) {
      return;
    }
    auto& owner = *static_cast<BrowserAdapter*>(self);
    owner.location_->OnNativeState(*state);
    const bool open = (state->flags & KR_ADDRESS_OPEN) != 0;
    const bool chat = (state->flags & KR_ADDRESS_CHAT) != 0;
    // The bar of a page says nothing about how the next new tab should start.
    if (owner.agent_panel_ &&
        (chat || (open && (state->flags & KR_ADDRESS_NEW_TAB)))) {
      owner.agent_panel_->FieldOpened(chat);
    }
    if (auto* services = owner.browser_services_.get();
        services && services->address_visible_ != open) {
      // Set now, so that the state sent for every key press changes nothing.
      services->address_visible_ = open;
      std::ignore = owner.session_.Defer(
          base::BindOnce(&BrowserServices::AddressVisibility,
                         services->weak_factory_.GetWeakPtr(), open));
    }
  };
  host.onboarding_visibility_changed = [](void* self, bool visible) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (owner.browser_services_)
      std::ignore = owner.session_.Defer(base::BindOnce(
          &BrowserServices::OnboardingVisibility,
          owner.browser_services_->weak_factory_.GetWeakPtr(), visible));
  };
  host.settings_visibility_changed = [](void* self, uint32_t section,
                                        bool visible) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (owner.browser_services_)
      std::ignore = owner.session_.Defer(
          base::BindOnce(&BrowserServices::SettingsVisibility,
                         owner.browser_services_->weak_factory_.GetWeakPtr(),
                         section, visible));
  };
  host.manage_local_model = [](void* self, uint32_t kind, uint32_t id,
                               uint32_t command) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    return owner.browser_services_ && owner.browser_services_->models_
               ? owner.browser_services_->models_->Command(kind, id, command)
               : KR_ERR_UNSUPPORTED;
  };
  // Without these two, the interface has no page or setup step for sync.
#if BUILDFLAG(KRYPTON_HAS_SYNC)
  host.observe_sync = [](void* self, bool visible) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (owner.browser_services_) {
      std::ignore = owner.session_.Defer(base::BindOnce(
          &BrowserServices::SyncVisibility,
          owner.browser_services_->weak_factory_.GetWeakPtr(), visible));
    }
  };
  host.sync_action = [](void* self, const KrSyncAction* action) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (!KR_HAS_FIELD(action, KrSyncAction, text)) {
      return KR_ERR_INVALID_ARGUMENT;
    }
    return owner.browser_services_ && owner.browser_services_->sync_
               ? owner.browser_services_->sync_->Act(*action)
               : KR_ERR_UNSUPPORTED;
  };
#endif
  host.start_import = [](void* self, KrImportSourceId source,
                         uint32_t items) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    return owner.browser_services_
               ? owner.browser_services_->StartImport(source, items)
               : KR_ERR_UNSUPPORTED;
  };
  host.request_default_browser = [](void* self) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    return owner.browser_services_ ? owner.browser_services_->RequestDefault()
                                   : KR_ERR_UNSUPPORTED;
  };
  host.set_default_search_engine = [](void* self,
                                      KrSearchEngineId engine) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    return owner.browser_services_
               ? owner.browser_services_->search_.Choose(engine)
               : KR_ERR_UNSUPPORTED;
  };
  host.onboarding_finished = [](void* self,
                                const KrOnboardingResult* result) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (!owner.browser_services_ ||
        !KR_HAS_FIELD(result, KrOnboardingResult, last_step) ||
        result->outcome > KR_ONBOARDING_CLOSED ||
        result->last_step > KR_ONBOARDING_STEP_SYNC) {
      return;
    }
    const KrOnboardingResult copy{sizeof(copy), result->outcome,
                                  result->last_step};
    std::ignore = owner.session_.Defer(base::BindOnce(
        &BrowserServices::OnboardingFinished,
        owner.browser_services_->weak_factory_.GetWeakPtr(), copy));
  };
  host.edit_setting = [](void* self, const KrSettingsEdit* edit) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (!owner.browser_services_ || !KR_HAS_FIELD(edit, KrSettingsEdit, value))
      return KR_ERR_INVALID_ARGUMENT;
    const KrSettingsEdit copy{sizeof(copy), edit->request_id, edit->setting,
                              edit->value};
    return owner.browser_services_->EditSetting(copy);
  };
  host.invoke_settings_action = [](void* self, uint64_t request,
                                   uint32_t action) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    return owner.browser_services_
               ? owner.browser_services_->InvokeAction(request, action)
               : KR_ERR_UNSUPPORTED;
  };
}

}  // namespace krypton_ui
