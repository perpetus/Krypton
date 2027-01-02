#include "chrome/browser/krypton_agent/session_calls.h"

#include <utility>

namespace krypton_agent {

PendingCall::PendingCall() = default;
PendingCall::PendingCall(std::string call_id,
                         std::string name,
                         base::DictValue arguments)
    : call_id(std::move(call_id)),
      name(std::move(name)),
      arguments(std::move(arguments)) {}
PendingCall::PendingCall(PendingCall&&) = default;
PendingCall& PendingCall::operator=(PendingCall&&) = default;
PendingCall::~PendingCall() = default;

}  // namespace krypton_agent
