#include "chrome/browser/krypton_agent/browser_prompt_gate.h"

#include <memory>
#include <utility>

#include "base/supports_user_data.h"
#include "chrome/browser/krypton_agent/browser_page_dialog.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace krypton_agent {
namespace {

constexpr int kPromptGate = 0;
constexpr int kHiddenResearch = 0;

class HiddenResearchThrottle final : public content::NavigationThrottle {
 public:
  explicit HiddenResearchThrottle(content::NavigationThrottleRegistry& registry)
      : NavigationThrottle(registry) {}

  ThrottleCheckResult WillStartRequest() override { return Check(false); }
  ThrottleCheckResult WillRedirectRequest() override { return Check(true); }
  ThrottleCheckResult WillCommitWithoutUrlLoader() override {
    return Check(false);
  }
  const char* GetNameForLogging() override { return "KryptonHiddenResearch"; }

 private:
  ThrottleCheckResult Check(bool redirected) {
    return AllowAgentNavigation(*navigation_handle(), redirected)
               ? PROCEED
               : CANCEL_AND_IGNORE;
  }
};

class PromptGate final : public base::SupportsUserData::Data {
 public:
  explicit PromptGate(AgentTabGate gate) : gate(std::move(gate)) {}

  const AgentTabGate gate;
  content::WeakDocumentPtr file_picker_document;
};

PromptGate* GetPromptGate(content::WebContents* contents) {
  return contents
             ? static_cast<PromptGate*>(contents->GetUserData(&kPromptGate))
             : nullptr;
}

// The answer can unbind the gate, so the callbacks run from a copy.
AgentTabGate CopyGate(content::WebContents* contents) {
  const auto* gate = GetPromptGate(contents);
  return gate ? gate->gate : AgentTabGate();
}

}  // namespace

AgentTabGate::AgentTabGate() = default;
AgentTabGate::AgentTabGate(
    base::RepeatingCallback<bool()> pause,
    base::RepeatingCallback<bool(content::NavigationHandle&, bool)> navigate,
    base::RepeatingCallback<void(const GURL&)> open_window,
    base::RepeatingCallback<bool()> page_dialog)
    : pause(std::move(pause)),
      navigate(std::move(navigate)),
      open_window(std::move(open_window)),
      page_dialog(std::move(page_dialog)) {}
AgentTabGate::AgentTabGate(const AgentTabGate&) = default;
AgentTabGate::~AgentTabGate() = default;

bool PauseForBrowserPrompt(content::WebContents* contents) {
  const auto gate = CopyGate(contents);
  return gate.pause && gate.pause.Run();
}

bool ArmAgentFilePicker(content::RenderFrameHost& frame) {
  auto* contents = content::WebContents::FromRenderFrameHost(&frame);
  auto* gate = GetPromptGate(contents);
  if (!gate || contents->GetPrimaryMainFrame() != &frame) {
    return false;
  }
  gate->file_picker_document = frame.GetWeakDocumentPtr();
  return true;
}

void DisarmAgentFilePicker(content::WebContents* contents) {
  if (auto* gate = GetPromptGate(contents)) {
    gate->file_picker_document = {};
  }
}

bool ConsumeAgentFilePicker(content::RenderFrameHost& frame) {
  auto* contents = content::WebContents::FromRenderFrameHost(&frame);
  auto* gate = GetPromptGate(contents);
  if (!gate || contents->GetPrimaryMainFrame() != &frame ||
      gate->file_picker_document.AsRenderFrameHostIfValid() != &frame) {
    return false;
  }
  gate->file_picker_document = {};
  return true;
}

bool NotifyAgentOfPageDialog(content::WebContents& contents) {
  const auto gate = CopyGate(&contents);
  return gate.page_dialog && gate.page_dialog.Run();
}

void NotifyAgentOfNewWindow(content::WebContents* contents,
                            const GURL& address) {
  if (const auto gate = CopyGate(contents); gate.open_window) {
    gate.open_window.Run(address);
  }
}

bool BindBrowserPromptGate(content::WebContents& contents, AgentTabGate gate) {
  if (contents.GetUserData(&kPromptGate)) {
    return false;
  }
  contents.SetUserData(&kPromptGate,
                       std::make_unique<PromptGate>(std::move(gate)));
  return true;
}

bool AllowAgentNavigation(content::NavigationHandle& navigation,
                          bool redirected) {
  const auto gate = CopyGate(navigation.GetWebContents());
  return gate.navigate && gate.navigate.Run(navigation, redirected);
}

void UnbindBrowserPromptGate(content::WebContents& contents) {
  contents.RemoveUserData(&kPromptGate);
  DismissAgentPageDialog(contents);
}

void MarkHiddenResearch(content::WebContents& contents) {
  contents.SetUserData(&kHiddenResearch,
                       std::make_unique<base::SupportsUserData::Data>());
}

bool IsHiddenResearch(const content::WebContents* contents) {
  return contents && contents->GetUserData(&kHiddenResearch);
}

void AddHiddenResearchThrottle(content::NavigationThrottleRegistry& registry) {
  if (IsHiddenResearch(registry.GetNavigationHandle().GetWebContents())) {
    registry.AddThrottle(std::make_unique<HiddenResearchThrottle>(registry));
  }
}

}  // namespace krypton_agent
