// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

// What the interface asks for around the assistant, and where its chat is.

#include <cmath>
#include <memory>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/krypton_agent/agent_component.h"
#include "chrome/browser/krypton_agent/agent_session.h"
#include "chrome/browser/krypton_agent/chat/chat_look.h"
#include "chrome/browser/krypton_privacy_features/registry.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/agent_panel.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/layout_prefs.h"
#include "chrome/browser/ui/krypton_ui/native_backdrop.h"
#include "chrome/browser/ui/krypton_ui/native_window.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/krypton_privacy_features/privacy_features.h"
#include "components/prefs/pref_service.h"
#include "krypton_ui/abi.h"
#include "ui/base/page_transition_types.h"
#include "ui/gfx/geometry/rect_f.h"
#include "url/gurl.h"

namespace krypton_ui {

void BrowserAdapter::BindAgent(KrBrowser& host) {
  if (!agent_panel_) {
    agent_panel_ = std::make_unique<AgentPanel>(*browser_, session_, *plugins_);
  }
  host.agent_panel_visibility_changed = [](void* self, bool visible) noexcept {
    if (auto* panel = static_cast<BrowserAdapter*>(self)->agent_panel_.get()) {
      panel->SetVisible(visible);
    }
  };
  host.set_agent_chat_bounds = [](void* self, KrRect bounds) noexcept {
    if (auto* panel = static_cast<BrowserAdapter*>(self)->agent_panel_.get()) {
      panel->SetBounds(bounds);
    }
  };
  host.agent_command = [](void* self, const KrAgentCommand* command) noexcept {
    auto* panel = static_cast<BrowserAdapter*>(self)->agent_panel_.get();
    return panel ? panel->Command(command) : KR_ERR_UNSUPPORTED;
  };
  host.agent_request_response = [](void* self, KrAgentRecordId id,
                                   uint32_t decision) noexcept {
    auto* panel = static_cast<BrowserAdapter*>(self)->agent_panel_.get();
    return panel ? panel->Respond(id, decision) : KR_ERR_UNSUPPORTED;
  };
  host.agent_program_action = [](void* self,
                                 const KrAgentProgramAction* action) noexcept {
    auto* panel = static_cast<BrowserAdapter*>(self)->agent_panel_.get();
    return panel ? panel->ActOnProgram(action) : KR_ERR_UNSUPPORTED;
  };
  host.agent_site_flags = [](void* self, KrStr site) noexcept {
    auto* panel = static_cast<BrowserAdapter*>(self)->agent_panel_.get();
    return panel ? panel->SiteFlags(site) : 0u;
  };
  host.set_agent_surface = [](void* self, KrRect bounds,
                              float radius) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    const bool valid = std::isfinite(bounds.x) && std::isfinite(bounds.y) &&
                       std::isfinite(bounds.width) &&
                       std::isfinite(bounds.height) && bounds.width > 0 &&
                       bounds.height > 0 && std::isfinite(radius) &&
                       radius >= 0;
    owner.agent_surface_ = valid ? bounds : KrRect{};
    owner.agent_surface_radius_ = valid ? radius : 0;
    owner.UpdateAgentSurface();
  };
  host.set_agent_look = [](void* self, const KrAgentLook* look) noexcept {
    if (!KR_HAS_FIELD(look, KrAgentLook, accent_text)) {
      return;
    }
    auto& owner = *static_cast<BrowserAdapter*>(self);
    owner.agent_surface_color_ = look->background;
    owner.UpdateAgentSurface();
    if (owner.agent_panel_) {
      owner.agent_panel_->SetLook(
          {.dark = (look->flags & KR_AGENT_LOOK_DARK) != 0,
           .colors =
               krypton_agent::ChatColors{.background = look->background,
                                         .border = look->border,
                                         .text = look->text,
                                         .accent = look->accent,
                                         .accent_text = look->accent_text}});
    }
  };
  host.open_agent_chat = [](void* self) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (!owner.agent_panel_ || !owner.agent_panel_->has_own_tab()) {
      return false;
    }
    return owner.session_.Defer(base::BindOnce(
        &BrowserAdapter::OpenAgentTab, owner.weak_factory_.GetWeakPtr(),
        owner.CaptureCommand(IDC_NEW_TAB, false)));
  };
}

void BrowserAdapter::OpenAgentTab(base::OnceClosure fallback) {
  if (!agent_panel_ || !agent_panel_->has_own_tab() ||
      !chrome::AddSelectedTabWithURL(&*browser_,
                                     GURL(krypton_agent::kAgentNewTabUrl),
                                     ui::PAGE_TRANSITION_AUTO_TOPLEVEL)) {
    std::move(fallback).Run();
  } else if (agent_panel_) {
    agent_panel_->Show();
  }
}

void BrowserAdapter::ObserveAgentFeature() {
  auto* registry = krypton::privacy::GetRegistry();
  if (!registry) {
    return;
  }
  agent_privacy_changed_ = registry->Observe(base::BindRepeating(
      [](base::WeakPtr<BrowserAdapter> owner, krypton::privacy::Id id) {
        if (!owner || owner->closed_ || id != krypton::privacy::Id::kAiAgent) {
          return;
        }
        if (!krypton_agent::IsProductionAgentEnabled()) {
          owner->WindowPrefs().ClearPref(kAgentChatNewTabOverridePref);
        }
        owner->PublishLayout();
        if (owner->agent_panel_) {
          owner->agent_panel_->PrivacyChanged();
        }
      },
      weak_factory_.GetWeakPtr()));
}

void BrowserAdapter::UpdateAgentSurface() {
  if (closed_ || !backdrop_) {
    return;
  }
  gfx::RectF surface;
  const auto client = agent_surface_.width > 0 && agent_surface_.height > 0
                          ? ReadNativeClientOrigin(view_->GetWidget())
                          : std::nullopt;
  if (client) {
    // Module coordinates are DIPs from the native client origin.
    const auto view = view_->GetBoundsInScreen().origin();
    surface = gfx::RectF(agent_surface_.x + client->x() - view.x(),
                         agent_surface_.y + client->y() - view.y(),
                         agent_surface_.width, agent_surface_.height);
  }
  const bool had_hole = backdrop_->has_hole();
  if (!backdrop_->SetHole(surface, agent_surface_radius_,
                          agent_surface_color_)) {
    return;
  }
  if (had_hole != backdrop_->has_hole()) {
    UpdateFrameMaterial();
  }
  if (page_corner_overlays_) {
    page_corner_overlays_->BackdropChanged();
  }
  view_->SchedulePaint();
}

}  // namespace krypton_ui
