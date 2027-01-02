#ifndef CHROME_BROWSER_KRYPTON_AGENT_READY_FORMS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_READY_FORMS_H_

#include <string>
#include <string_view>

#include "base/types/expected.h"
#include "base/values.h"

namespace krypton_agent {

struct ReadyForm {
  std::string kind;
  base::DictValue data;
  // One color of the subject as #rrggbb, or nothing.
  std::string color;

  const std::string& title() const;
};

base::DictValue ReadyFormSchema();
base::expected<ReadyForm, std::string> ValidateReadyForm(
    const base::DictValue& arguments);
std::string ReadyFormDocument(const ReadyForm& form);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_READY_FORMS_H_
