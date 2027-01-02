#include "chrome/browser/krypton_agent/helper_protocol.h"

#include <string>
#include <utility>

namespace krypton_agent {

base::DictValue HelperRequest(std::string_view id,
                              std::string_view method,
                              base::DictValue params) {
  return base::DictValue()
      .Set("v", kHelperProtocol)
      .Set("type", "request")
      .Set("id", id)
      .Set("method", method)
      .Set("params", std::move(params));
}

bool IsHelperFrame(const base::DictValue& frame) {
  return frame.FindInt("v") == kHelperProtocol;
}

bool IsHelperWelcome(const base::DictValue& result, std::string_view version) {
  const auto* reported = result.FindString("sidecar_version");
  return reported && *reported == version &&
         result.FindInt("protocol_version") == kHelperProtocol &&
         result.FindBoolByDottedPath("capabilities.profile_sessions_v2")
             .value_or(false);
}

}  // namespace krypton_agent
