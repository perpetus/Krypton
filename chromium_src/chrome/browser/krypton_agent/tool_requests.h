#ifndef CHROME_BROWSER_KRYPTON_AGENT_TOOL_REQUESTS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_TOOL_REQUESTS_H_

#include <memory>

#include "chrome/browser/actor/actor_surface_handle.h"

namespace actor {
class ToolRequest;
}

namespace krypton_agent {

struct PageOutline;
struct PendingCall;

// The browser's own action for a call. Nothing where the call doesn't name one.
// `page` is a reading from just now.
std::unique_ptr<actor::ToolRequest> BuildRequest(
    const PendingCall& call,
    actor::ActorSurfaceHandle surface,
    const PageOutline& page);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_TOOL_REQUESTS_H_
