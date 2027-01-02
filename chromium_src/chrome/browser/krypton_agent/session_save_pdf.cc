#include "chrome/browser/krypton_agent/agent_session_internal.h"

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "printing/buildflags/buildflags.h"
#include "ui/base/base_window.h"

namespace krypton_agent {

void AgentSession::SavePdf(const PendingCall& call, WorkTab& tab) {
#if BUILDFLAG(ENABLE_PRINT_PREVIEW)
  const auto can_print = [this, handle = tab.handle] {
    auto* owner = window();
    const auto* active = owner ? owner->GetActiveTabInterface() : nullptr;
    return owner && owner->GetWindow() && owner->GetWindow()->IsActive() &&
           active && active->GetHandle() == handle &&
           !profile().GetPrefs()->GetBoolean(prefs::kPrintPreviewDisabled) &&
           chrome::CanPrint(owner) && chrome::CanSavePage(owner);
  };
  if (!can_print()) {
    Finish(call.call_id,
           "This works only for the tab that the user sees. Show it first with "
           "krypton_activate_tab.",
           true);
    return;
  }
  Finish(call.call_id,
         "The print window opens now. The user picks Save as PDF and the "
         "place there.");
  const auto self = weak_factory_.GetWeakPtr();
  // The print window belongs to the user, and so does the tab until then.
  if (PauseForNativePrompt() && self && IsRunning() && can_print()) {
    chrome::Print(window());
  }
#else
  Finish(call.call_id, "This build can't save pages as PDF.", true);
#endif
}

}  // namespace krypton_agent
