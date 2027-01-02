#include "chrome/browser/krypton_agent/permission_level.h"

#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace krypton_agent {
namespace {

// The lowest levels at which a step may ask, and at which it just runs.
struct Rule {
  PermissionLevel asks;
  PermissionLevel runs;
};

// Above every level.
constexpr auto kNever = static_cast<PermissionLevel>(
    static_cast<int>(PermissionLevel::kMaxValue) + 1);

constexpr Rule RuleFor(Step step) {
  using enum PermissionLevel;
  switch (step) {
    case Step::kLook:
    case Step::kReadLinked:
      return {kReadOnly, kReadOnly};
    case Step::kSeeTabs:
    case Step::kReadTab:
    case Step::kReadAddress:
    case Step::kOpenSite:
      return {kReadOnly, kAuto};
    case Step::kArrangeTabs:
      return {kAskFirst, kAskFirst};
    case Step::kActOnPage:
    case Step::kCloseTabs:
      return {kAskFirst, kAuto};
    case Step::kPrivateHistory:
    case Step::kSendDataElsewhere:
      return {kReadOnly, kFullAccess};
    case Step::kConsequential:
      return {kAskFirst, kFullAccess};
    case Step::kSecret:
      return {kAskFirst, kNever};
  }
}

}  // namespace

void RegisterPermissionLevel(PrefRegistrySimple* registry) {
  registry->RegisterIntegerPref(kPermissionLevel,
                                static_cast<int>(PermissionLevel::kAskFirst));
}

PermissionLevel GetPermissionLevel(const PrefService& prefs) {
  const int level = prefs.GetInteger(kPermissionLevel);
  return level >= 0 && level <= static_cast<int>(PermissionLevel::kMaxValue)
             ? static_cast<PermissionLevel>(level)
             : PermissionLevel::kAskFirst;
}

Permission CheckStep(PermissionLevel level, Step step, bool careful) {
  const auto rule = RuleFor(step);
  if (level < rule.asks) {
    return Permission::kRefuse;
  }
  // Being careful adds questions. It doesn't take away what the user can allow.
  const bool lower = careful && level != PermissionLevel::kReadOnly;
  const auto effective =
      lower ? static_cast<PermissionLevel>(static_cast<int>(level) - 1) : level;
  return effective < rule.runs ? Permission::kAsk : Permission::kAllow;
}

}  // namespace krypton_agent
