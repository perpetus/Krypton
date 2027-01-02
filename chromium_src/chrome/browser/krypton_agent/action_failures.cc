#include "chrome/browser/krypton_agent/action_failures.h"

#include <string_view>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"

namespace krypton_agent {
namespace {

std::string_view Reason(actor::mojom::ActionResultCode code) {
  using Code = actor::mojom::ActionResultCode;
  switch (code) {
    case Code::kUrlBlocked:
    case Code::kTriggeredNavigationBlocked:
    case Code::kActionsBlockedForSiteRisk:
    case Code::kCrossOriginNavigation:
      return "The page tried to go to a site that this chat may not open yet. "
             "Use open_url with its address, so that the user can allow it";
    case Code::kActionsBlockedSafeBrowsingDisabled:
      return "The action needs Safe Browsing, which is off";
    case Code::kActionsBlockedByEnterprisePolicy:
    case Code::kActionBlockedByEnterpriseContentScan:
      return "The organization that manages this browser doesn't allow it";
    case Code::kActionsBlockedForScheme:
    case Code::kExternalProtocolNavigationBlocked:
      return "The browser doesn't open this kind of address for a chat";
    case Code::kActionsBlockedOnErrorPage:
    case Code::kNavigateCommittedErrorPage:
    case Code::kHistoryErrorPage:
      return "The page didn't load. The browser shows an error page";
    case Code::kFrameWentAway:
    case Code::kInvalidDomNodeId:
    case Code::kFrameLocationChangedSinceObservation:
    case Code::kObservedTargetElementDestroyed:
    case Code::kObservedTargetElementChanged:
    case Code::kHistoryNavigationEntryChanged:
    case Code::kUserNavigatedAway:
      return "The page changed in the meantime. Read it again, then retry "
             "with the new number";
    case Code::kElementDisabled:
    case Code::kSelectOptionDisabled:
      return "The element is disabled. Something else on the page may have to "
             "be filled in first";
    case Code::kElementOffscreen:
    case Code::kCoordinatesOutOfBounds:
      return "The element can't be scrolled into view. Use scroll_to first";
    case Code::kTargetNodeInteractionPointObscured:
      return "Something covers the element, such as a banner or a window of "
             "the page. Read the page, close that first, then retry";
    case Code::kToolTimeout:
      return "The page took too long. Read it to see where it is now";
    case Code::kNavigateInvalidUrl:
      return "The address isn't valid";
    case Code::kTypeUnsupportedCharacters:
    case Code::kTypeFailedMappingCharToKey:
    case Code::kTypeInvalidTextEncoding:
      return "The text has characters that can't be typed";
    case Code::kArgumentsInvalid:
    case Code::kEmptyActionSequence:
    case Code::kClickMissingTarget:
    case Code::kClickMissingType:
    case Code::kClickInvalidCount:
    case Code::kScrollMissingDirection:
    case Code::kScrollMissingDistance:
      return "The arguments don't fit this action";
    case Code::kTabWentAway:
    case Code::kWindowWentAway:
      return "The tab closed";
    case Code::kTaskWentAway:
    case Code::kInvalidTaskStateForAct:
      return "The browser gave up control of the tab. Try once more";
    case Code::kTaskPaused:
      return "The user has control of the tab";
    case Code::kActionTargetCrossProfile:
      return "The tab belongs to another profile";
    case Code::kNavigateFailedToStart:
    case Code::kHistoryNoNavigationsCreated:
    case Code::kHistoryCancelledBeforeStart:
    case Code::kHistoryFailedBeforeCommit:
      return "The page didn't open. It may be a download or not allowed yet";
    case Code::kHistoryNoBackEntries:
    case Code::kHistoryNoForwardEntries:
      return "The tab has no page in that direction";
    case Code::kScrollNoScrollingElement:
    case Code::kScrollTargetNotUserScrollable:
      return "This part of the page doesn't scroll. Leave node out to scroll "
             "the page itself";
    case Code::kScrollOffsetDidNotChange:
      return "It's already scrolled as far as it goes";
    case Code::kSelectInvalidElement:
      return "The element isn't a selection list. Click it instead";
    case Code::kSelectNoSuchOption:
      return "The list doesn't have this option";
    case Code::kTypeTargetNotElement:
    case Code::kTypeTargetNotFocusable:
      return "The element doesn't take text. Use the number of the field "
             "itself";
    case Code::kClickSuppressed:
    case Code::kTypeKeyDownSuppressed:
      return "The page ignored the input";
    default:
      return "The browser couldn't do it";
  }
}

}  // namespace

std::string DescribeActionFailure(actor::mojom::ActionResultCode code) {
  return base::StrCat({Reason(code), " (code ",
                       base::NumberToString(static_cast<int>(code)), ")."});
}

}  // namespace krypton_agent
