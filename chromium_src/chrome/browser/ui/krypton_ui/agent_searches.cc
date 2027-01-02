// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_searches.h"

#include <algorithm>
#include <utility>

#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_provider_client.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_scheme_classifier.h"
#include "chrome/browser/profiles/profile.h"
#include "components/omnibox/browser/autocomplete_controller_config.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/autocomplete_match_type.h"
#include "components/omnibox/browser/autocomplete_provider.h"
#include "components/omnibox/browser/autocomplete_result.h"
#include "third_party/metrics_proto/omnibox_event.pb.h"

namespace krypton_ui {
namespace {

// A question this long is no search any more.
constexpr size_t kMaxTextBytes = 200;
constexpr size_t kMaxSearches = 6;

}  // namespace

AgentSearches::AgentSearches(Profile& profile, base::RepeatingClosure changed)
    : profile_(profile), changed_(std::move(changed)) {}

AgentSearches::~AgentSearches() {
  if (controller_) {
    controller_->RemoveObserver(this);
  }
}

void AgentSearches::Suggest(std::string_view text) {
  if (text == asked_) {
    return;
  }
  asked_ = text.size() <= kMaxTextBytes ? std::string(text) : std::string();
  if (asked_.empty()) {
    if (controller_) {
      controller_->Stop(AutocompleteStopReason::kClobbered);
    }
    text_.clear();
    if (!std::exchange(searches_, {}).empty()) {
      changed_.Run();
    }
    return;
  }
  if (!controller_) {
    controller_ = std::make_unique<AutocompleteController>(
        std::make_unique<ChromeAutocompleteProviderClient>(&*profile_),
        AutocompleteControllerConfig{.provider_types = static_cast<int>(
                                         AutocompleteProvider::Type::kSearch)});
    controller_->AddObserver(this);
  }
  AutocompleteInput input(base::UTF8ToUTF16(asked_),
                          metrics::OmniboxEventProto::OTHER,
                          ChromeAutocompleteSchemeClassifier(&*profile_));
  input.set_prevent_inline_autocomplete(true);
  controller_->Start(input);
}

void AgentSearches::OnResultChanged(AutocompleteController* controller,
                                    bool /*default_match_changed*/) {
  std::vector<std::string> searches;
  for (const AutocompleteMatch& match : controller->result()) {
    // The engine's words only, and not the text itself or a past address.
    if (!AutocompleteMatch::IsSearchType(match.type) ||
        match.type == omnibox::AutocompleteMatchType::kSearchWhatYouTyped ||
        searches.size() == kMaxSearches) {
      continue;
    }
    auto search = base::UTF16ToUTF8(match.fill_into_edit);
    if (!search.empty() && std::ranges::find(searches, search) == searches.end()) {
      searches.push_back(std::move(search));
    }
  }
  if (searches.empty() && !controller->done()) {
    return;  // The last ones stay until the next ones are there.
  }
  if (searches != searches_ || text_ != asked_) {
    searches_ = std::move(searches);
    text_ = asked_;
    changed_.Run();
  }
}

}  // namespace krypton_ui
