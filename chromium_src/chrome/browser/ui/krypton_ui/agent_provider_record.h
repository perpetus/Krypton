// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PROVIDER_RECORD_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PROVIDER_RECORD_H_

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/values.h"
#include "chrome/browser/krypton_agent/launch_authorization.h"
#include "krypton_ui/abi/core/types.h"

class PrefService;
struct KrShellUI;

// What a provider's record says. The component writes it, except for the keys
// below.
namespace krypton_ui::provider {

// Added by the browser: its place in the list, the user's consent, and how far
// connecting it is (KrAgentSetup and KrAgentSetupError).
inline constexpr char kOrder[] = "panel_order";
inline constexpr char kConsented[] = "panel_consented";
inline constexpr char kSetup[] = "panel_setup";
inline constexpr char kSetupError[] = "panel_setup_error";
// How much of a download is there, in percent.
inline constexpr char kSetupProgress[] = "panel_setup_progress";
// What connecting it downloads first, in bytes.
inline constexpr char kDownload[] = "panel_download";
// The IDs of the models that the user keeps.
inline constexpr char kFavorites[] = "panel_favorites";

bool RunsInJob(const base::DictValue& provider);
bool HasWebAccess(const base::DictValue& provider);
// Works with nothing but the browser's tools.
bool IsBrowserOnly(const base::DictValue& provider);
bool HasConsent(const PrefService& prefs, const base::DictValue& provider);

// How the browser starts it. None for a record that doesn't say.
std::optional<krypton_agent::ProviderLaunchRequest> LaunchRequest(
    const base::DictValue& provider);

// The name of the model's reasoning option together with `level`, if the model
// has that level. Otherwise both are empty, and its default applies.
std::pair<std::string, std::string> ReasoningChoice(
    const base::DictValue& provider,
    std::string_view model,
    std::string_view level);

void Publish(const KrShellUI& ui,
             KrAgentProviderId id,
             const base::DictValue& provider);

}  // namespace krypton_ui::provider

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_PROVIDER_RECORD_H_
