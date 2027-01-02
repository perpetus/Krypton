#include "chrome/browser/krypton_agent/question.h"

#include <algorithm>

#include "base/strings/strcat.h"

namespace krypton_agent {

std::string Question::Text() const {
  return base::StrCat({title, "\n", detail, "\n", target, "\n",
                       address.possibly_invalid_spec()});
}

base::DictValue Question::ToValue() const {
  auto value = base::DictValue()
                   .Set("title", title)
                   .Set("detail", detail)
                   .Set("target", target);
  if (!address.is_empty()) {
    value.Set("url", address.spec());
    value.Set("navigation", true);
    value.Set("can_always_allow", can_always_allow);
  }
  return value;
}

}  // namespace krypton_agent
