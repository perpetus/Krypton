#ifndef CHROME_BROWSER_KRYPTON_AGENT_CHAT_RENDER_SOURCE_H_
#define CHROME_BROWSER_KRYPTON_AGENT_CHAT_RENDER_SOURCE_H_

class Profile;

namespace krypton_agent {

// Serves the drawings of this profile's chats, the kit they can use, and the
// public libraries they name.
void AddRenderSource(Profile& profile);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_CHAT_RENDER_SOURCE_H_
