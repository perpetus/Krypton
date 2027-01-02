#ifndef CHROME_BROWSER_KRYPTON_AGENT_CHOICE_PREFS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_CHOICE_PREFS_H_

#include <optional>
#include <string>
#include <string_view>

#include "base/values.h"

class PrefRegistrySimple;
class PrefService;

namespace krypton_agent {

inline constexpr char kVisualAnswers[] = "krypton.agent.visual_answers";
inline constexpr char kSuggestPrompts[] = "krypton.agent.suggest_prompts";
inline constexpr char kSuggestHandOver[] = "krypton.agent.suggest_hand_over";
inline constexpr char kProgramAccess[] = "krypton.agent.program_access";
inline constexpr char kNewTabStart[] = "krypton.agent.new_tab_start";
inline constexpr char kLastUsedChat[] = "krypton.agent.last_used_chat";
inline constexpr char kNextModel[] = "krypton.agent.next_model";
// How wide the user made the chat beside a page, in DIPs. 0 for the default.
inline constexpr char kChatWidth[] = "krypton.agent.chat_width";
inline constexpr char kFavoriteModels[] = "krypton.agent.favorite_models";
inline constexpr char kKnownProviders[] = "krypton.agent.known_providers";

// When answers come with cards, drawings and pictures.
enum class VisualAnswers { kAutomatic = 0, kOnRequest = 1, kOff = 2 };
// What the search bar of a new tab starts with.
enum class NewTabStart { kSearch = 0, kChat = 1, kLastUsed = 2 };

// What the user picked for their next chat in the search bar.
struct NextModel {
  std::string provider;
  std::string model;
  std::string reasoning;  // empty for the model's default
};

void RegisterChoicePrefs(PrefRegistrySimple* registry);

VisualAnswers GetVisualAnswers(const PrefService& prefs);
NewTabStart GetNewTabStart(const PrefService& prefs);
bool NewTabStartsWithChat(const PrefService& prefs);

std::optional<NextModel> GetNextModel(const PrefService& prefs);
void SetNextModel(PrefService& prefs, const NextModel& choice);

// The IDs of the provider's models that the user keeps at the top.
base::ListValue GetFavoriteModels(const PrefService& prefs,
                                  std::string_view provider);
// Returns false when there are too many.
bool SetFavoriteModel(PrefService& prefs,
                      std::string_view provider,
                      std::string_view model,
                      bool favorite);

// Keeps the provider list for the next start, so that the model menu has its
// rows before the component runs. Only names and choices stay: no paths, no
// accounts and no messages.
void RememberProviders(PrefService& prefs, const base::ListValue& providers);

// Once AI is off, nothing of it stays behind.
void ForgetChoices(PrefService& prefs);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_CHOICE_PREFS_H_
