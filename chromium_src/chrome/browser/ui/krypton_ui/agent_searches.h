// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SEARCHES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SEARCHES_H_

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "components/omnibox/browser/autocomplete_controller.h"

class Profile;

namespace krypton_ui {

// What the user's search engine suggests for the text of a chat field. The
// engine gets the text only where the user lets it suggest in the address
// field, too.
class AgentSearches final : public AutocompleteController::Observer {
 public:
  AgentSearches(Profile& profile, base::RepeatingClosure changed);
  ~AgentSearches() override;

  AgentSearches(const AgentSearches&) = delete;
  AgentSearches& operator=(const AgentSearches&) = delete;

  // An empty `text` ends it.
  void Suggest(std::string_view text);

  const std::string& text() const { return text_; }
  const std::vector<std::string>& searches() const { return searches_; }

 private:
  // AutocompleteController::Observer:
  void OnResultChanged(AutocompleteController* controller,
                       bool default_match_changed) override;

  const raw_ref<Profile> profile_;
  const base::RepeatingClosure changed_;
  // Made for the first text.
  std::unique_ptr<AutocompleteController> controller_;
  std::string asked_;
  // The text that `searches_` belongs to.
  std::string text_;
  std::vector<std::string> searches_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_AGENT_SEARCHES_H_
