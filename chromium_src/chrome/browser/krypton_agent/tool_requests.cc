#include "chrome/browser/krypton_agent/tool_requests.h"

#include <string>
#include <string_view>

#include "base/time/time.h"
#include "chrome/browser/actor/tools/click_tool_request.h"
#include "chrome/browser/actor/tools/drag_and_release_tool_request.h"
#include "chrome/browser/actor/tools/history_tool_request.h"
#include "chrome/browser/actor/tools/media_control_tool_request.h"
#include "chrome/browser/actor/tools/move_mouse_tool_request.h"
#include "chrome/browser/actor/tools/navigate_tool_request.h"
#include "chrome/browser/actor/tools/scroll_to_tool_request.h"
#include "chrome/browser/actor/tools/scroll_tool_request.h"
#include "chrome/browser/actor/tools/select_tool_request.h"
#include "chrome/browser/actor/tools/translate_page_tool_request.h"
#include "chrome/browser/actor/tools/type_tool_request.h"
#include "chrome/browser/krypton_agent/page_keys.h"
#include "chrome/browser/krypton_agent/page_reader.h"
#include "chrome/browser/krypton_agent/session_calls.h"
#include "chrome/common/actor.mojom.h"
#include "components/actor/core/shared_types.h"

namespace krypton_agent {
namespace {

std::string Text(const base::DictValue& arguments, std::string_view key) {
  const auto* text = arguments.FindString(key);
  return text ? *text : std::string();
}

actor::ScrollToolRequest::Direction Direction(std::string_view name) {
  using enum actor::ScrollToolRequest::Direction;
  return name == "left"    ? kLeft
         : name == "right" ? kRight
         : name == "up"    ? kUp
                           : kDown;
}

actor::TypeToolRequest::Mode Mode(std::string_view name) {
  using enum actor::TypeToolRequest::Mode;
  return name == "prepend" ? kPrepend : name == "append" ? kAppend : kReplace;
}

}  // namespace

std::unique_ptr<actor::ToolRequest> BuildRequest(
    const PendingCall& call,
    actor::ActorSurfaceHandle surface,
    const PageOutline& page) {
  const auto& name = call.name;
  const auto& arguments = call.arguments;
  if (name == "open_url") {
    return std::make_unique<actor::NavigateToolRequest>(surface,
                                                        call.destination);
  }
  if (name == "go_back") {
    return std::make_unique<actor::HistoryBackToolRequest>(surface,
                                                           call.history);
  }
  if (name == "go_forward") {
    return std::make_unique<actor::HistoryForwardToolRequest>(surface,
                                                              call.history);
  }
  if (name == "reload_page") {
    return std::make_unique<actor::ReloadPageToolRequest>(surface);
  }
  if (name == "translate_page") {
    return std::make_unique<actor::TranslatePageToolRequest>(
        surface, Text(arguments, "target_language"));
  }
  if (name == "play_media") {
    return std::make_unique<actor::PlayMediaToolRequest>(surface);
  }
  if (name == "pause_media") {
    return std::make_unique<actor::PauseMediaToolRequest>(surface);
  }
  if (name == "seek_media") {
    return std::make_unique<actor::SeekMediaToolRequest>(
        surface, base::Seconds(arguments.FindDouble("seconds").value_or(0)));
  }

  // The rest works on an element, or scrolls the page itself.
  if (page.document.empty()) {
    return nullptr;
  }
  const auto element = [&](std::string_view key) {
    return actor::DomNode{.node_id = arguments.FindInt(key).value_or(0),
                          .document_identifier = page.document};
  };
  if (name == "drag_and_release") {
    return std::make_unique<actor::DragAndReleaseToolRequest>(
        surface, element("from"), element("to"));
  }
  const actor::PageTarget target = element("node");
  if (name == "press_key") {
    // Without a node it means the page, and the keys go to what has the focus.
    const auto keys = KeysAsText(Text(arguments, "key"),
                                 arguments.FindInt("times").value_or(1));
    return keys ? std::make_unique<actor::TypeToolRequest>(
                      surface, target, *keys, /*follow_by_enter=*/false,
                      actor::TypeToolRequest::Mode::kAppend)
                : nullptr;
  }
  if (name == "scroll_page") {
    using Granularity = actor::ScrollPageToolRequest::Granularity;
    return std::make_unique<actor::ScrollPageToolRequest>(
        surface, target,
        arguments.FindBool("to_end").value_or(false) ? Granularity::kDocument
                                                     : Granularity::kPage,
        Direction(Text(arguments, "direction")));
  }
  if (name == "click" || name == "set_checked" || name == "file_upload") {
    const auto found = page.targets.find(arguments.FindInt("node").value_or(0));
    const int inside =
        found == page.targets.end() ? 0 : found->second.click_node;
    const actor::PageTarget place =
        inside ? actor::DomNode{.node_id = inside,
                                .document_identifier = page.document}
               : target;
    return std::make_unique<actor::ClickToolRequest>(
        surface, place, actor::mojom::ClickType::kLeft,
        arguments.FindInt("count") == 2 ? actor::mojom::ClickCount::kDouble
                                        : actor::mojom::ClickCount::kSingle);
  }
  if (name == "move_mouse") {
    return std::make_unique<actor::MoveMouseToolRequest>(surface, target);
  }
  if (name == "type") {
    return std::make_unique<actor::TypeToolRequest>(
        surface, target, WithoutKeys(Text(arguments, "text")),
        arguments.FindBool("enter").value_or(false),
        Mode(Text(arguments, "mode")));
  }
  if (name == "select_option") {
    return std::make_unique<actor::SelectToolRequest>(
        surface, target, Text(arguments, "option"));
  }
  if (name == "scroll_to") {
    return std::make_unique<actor::ScrollToToolRequest>(surface, target);
  }
  return nullptr;
}

}  // namespace krypton_agent
