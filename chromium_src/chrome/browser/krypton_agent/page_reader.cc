#include "chrome/browser/krypton_agent/page_reader.h"

#include <algorithm>
#include <array>
#include <utility>

#include "base/i18n/time_formatting.h"
#include "base/memory/raw_ref.h"
#include "base/rand_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/bind_post_task.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/krypton_agent/privacy_filter.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/content_extraction/ai_page_content.mojom.h"

namespace krypton_agent {
namespace {

namespace proto = optimization_guide::proto;

constexpr size_t kMaxDepth = 80;
constexpr size_t kMaxNodes = 20000;
constexpr size_t kMaxRows = 4096;
constexpr size_t kMaxOutlineBytes = 768 * 1024;
constexpr size_t kMaxTextBytes = 1536;
constexpr size_t kLinkTextBytes = 512;
constexpr size_t kPartTextBytes = 160;
constexpr int kMinPictureSide = 64;
constexpr int kMaxChoices = 40;

// Where a node is for the user.
enum class Place { kOnScreen, kOffScreen, kHidden };

bool HasReason(const proto::ContentAttributes& attributes,
               proto::InteractionDisabledReason reason) {
  return std::ranges::find(
             attributes.interaction_info().interaction_disabled_reasons(),
             reason) !=
         attributes.interaction_info().interaction_disabled_reasons().end();
}

bool HasRole(const proto::ContentAttributes& attributes,
             proto::AnnotatedRole role) {
  return std::ranges::find(attributes.annotated_roles(), role) !=
         attributes.annotated_roles().end();
}

bool IsSensitive(const proto::ContentAttributes& attributes) {
  return attributes.redaction_decision() !=
             proto::REDACTION_DECISION_NO_REDACTION_NECESSARY ||
         attributes.form_control_data().form_control_type() ==
             proto::FORM_CONTROL_TYPE_INPUT_PASSWORD;
}

// Fields for payment details and codes, which only the user fills in. Names
// and addresses are ordinary data.
bool IsSecretField(const proto::FormControlData& control) {
  return std::ranges::any_of(
      control.coarse_autofill_field_type(), [](int field) {
        return field == proto::COARSE_AUTOFILL_FIELD_TYPE_OTP ||
               field == proto::COARSE_AUTOFILL_FIELD_TYPE_CREDIT_CARD;
      });
}

HandoffReason ClassifyHandoff(const proto::ContentAttributes& attributes) {
  switch (attributes.redaction_decision()) {
    case proto::REDACTION_DECISION_REDACTED_IS_OTP:
    case proto::REDACTION_DECISION_UNREDACTED_EMPTY_OTP_FIELD:
      return HandoffReason::kVerify;
    case proto::REDACTION_DECISION_UNREDACTED_EMPTY_PAYMENT_FIELD:
    case proto::REDACTION_DECISION_REDACTED_IS_SENSITIVE_PAYMENT_FIELD:
      return HandoffReason::kEnterInformation;
    default:
      if (IsSensitive(attributes)) {
        return HandoffReason::kSignIn;
      }
  }
  for (const auto field :
       attributes.form_control_data().coarse_autofill_field_type()) {
    if (field == proto::COARSE_AUTOFILL_FIELD_TYPE_OTP) {
      return HandoffReason::kVerify;
    }
    if (field == proto::COARSE_AUTOFILL_FIELD_TYPE_CREDIT_CARD) {
      return HandoffReason::kEnterInformation;
    }
  }
  const std::string label =
      base::ToLowerASCII(attributes.label().substr(0, 256));
  const std::string text =
      base::ToLowerASCII(attributes.text_data().text_content().substr(0, 256));
  for (const auto& value : {std::string_view(label), std::string_view(text)}) {
    if (value.contains("captcha") || value.contains("verify you are human") ||
        value.contains("verify that you are human")) {
      return HandoffReason::kVerify;
    }
    if (value.contains("sign in to continue") ||
        value.contains("log in to continue")) {
      return HandoffReason::kSignIn;
    }
    if (attributes.has_form_control_data() &&
        (value.contains("identity verification") ||
         value.contains("government id") || value.contains("passport number") ||
         value.contains("social security number"))) {
      return HandoffReason::kEnterInformation;
    }
  }
  return HandoffReason::kNone;
}

// Parts around the content: menus, banners, footers and ads.
bool IsAside(const proto::ContentAttributes& attributes) {
  switch (attributes.aria_role()) {
    case proto::AX_ROLE_BANNER:
    case proto::AX_ROLE_COMPLEMENTARY:
    case proto::AX_ROLE_CONTENTINFO:
    case proto::AX_ROLE_NAVIGATION:
      return true;
    default:
      return attributes.is_ad_related() ||
             HasRole(attributes, proto::ANNOTATED_ROLE_NAV) ||
             HasRole(attributes, proto::ANNOTATED_ROLE_ASIDE) ||
             HasRole(attributes, proto::ANNOTATED_ROLE_FOOTER);
  }
}

bool IsMain(const proto::ContentAttributes& attributes) {
  return attributes.aria_role() == proto::AX_ROLE_MAIN ||
         HasRole(attributes, proto::ANNOTATED_ROLE_MAIN);
}

bool IsHeading(const proto::ContentAttributes& attributes) {
  return attributes.attribute_type() == proto::CONTENT_ATTRIBUTE_HEADING ||
         attributes.aria_role() == proto::AX_ROLE_HEADING;
}

// The first cell of a table's row, or 0.
int FirstCell(const proto::ContentNode& node) {
  if (node.content_attributes().attribute_type() !=
      proto::CONTENT_ATTRIBUTE_TABLE_ROW) {
    return 0;
  }
  for (const auto& child : node.children_nodes()) {
    const auto& attributes = child.content_attributes();
    if (attributes.attribute_type() == proto::CONTENT_ATTRIBUTE_TABLE_CELL) {
      return attributes.common_ancestor_dom_node_id();
    }
  }
  return 0;
}

// Whether keys write there.
bool IsTextField(const proto::ContentAttributes& attributes) {
  if (std::ranges::contains(
          attributes.interaction_info().clickability_reasons(),
          proto::CLICKABILITY_REASON_EDITABLE)) {
    return true;
  }
  if (!attributes.has_form_control_data()) {
    return false;
  }
  switch (attributes.form_control_data().form_control_type()) {
    case proto::FORM_CONTROL_TYPE_INPUT_EMAIL:
    case proto::FORM_CONTROL_TYPE_INPUT_NUMBER:
    case proto::FORM_CONTROL_TYPE_INPUT_SEARCH:
    case proto::FORM_CONTROL_TYPE_INPUT_TELEPHONE:
    case proto::FORM_CONTROL_TYPE_INPUT_TEXT:
    case proto::FORM_CONTROL_TYPE_INPUT_URL:
    case proto::FORM_CONTROL_TYPE_TEXT_AREA:
      return true;
    default:
      return false;
  }
}

// Whether a click does something there. The engine only says what speaks for
// it.
enum class Clickable {
  kNo,
  // It listens for clicks, as wrappers around whole pages do too.
  kPerhaps,
  kYes,
};

Clickable ClickabilityOf(const proto::ContentAttributes& attributes) {
  const auto& interaction = attributes.interaction_info();
  // A part that only scrolls can be reached by keyboard as well.
  auto clickable = interaction.is_tabbable() && !interaction.has_scroller_info()
                       ? Clickable::kYes
                       : Clickable::kNo;
  for (const int reason : interaction.clickability_reasons()) {
    switch (reason) {
      case proto::CLICKABILITY_REASON_CLICKABLE_CONTROL:
      case proto::CLICKABILITY_REASON_EDITABLE:
      case proto::CLICKABILITY_REASON_CURSOR_POINTER:
      case proto::CLICKABILITY_REASON_ARIA_ROLE:
      case proto::CLICKABILITY_REASON_ARIA_HAS_POPUP:
      case proto::CLICKABILITY_REASON_ARIA_EXPANDED_TRUE:
      case proto::CLICKABILITY_REASON_ARIA_EXPANDED_FALSE:
      case proto::CLICKABILITY_REASON_ARIA_TOGGLE:
      case proto::CLICKABILITY_REASON_ARIA_SELECTABLE:
        return Clickable::kYes;
      case proto::CLICKABILITY_REASON_CLICK_HANDLER:
      case proto::CLICKABILITY_REASON_MOUSE_CLICK:
        clickable = std::max(clickable, Clickable::kPerhaps);
        break;
      default:
        break;  // Hovering and keys.
    }
  }
  return clickable;
}

// A word for the line, in the fewest characters that say it.
std::string RowRole(const proto::ContentAttributes& attributes) {
  const auto shorten = [](std::string_view name, std::string_view prefix) {
    if (name.starts_with(prefix)) {
      name.remove_prefix(prefix.size());
    }
    return base::ToLowerASCII(name);
  };
  if (attributes.has_form_control_data()) {
    return shorten(proto::FormControlType_Name(
                       attributes.form_control_data().form_control_type()),
                   "FORM_CONTROL_TYPE_");
  }
  if (attributes.has_anchor_data()) {
    return "link";
  }
  if (attributes.aria_role() == proto::AX_ROLE_BUTTON) {
    return "button";
  }
  if (attributes.attribute_type() == proto::CONTENT_ATTRIBUTE_CONTAINER) {
    return attributes.interaction_info().has_scroller_info() ? "scroll area"
                                                             : "element";
  }
  return shorten(proto::ContentAttributeType_Name(attributes.attribute_type()),
                 "CONTENT_ATTRIBUTE_");
}

// The text inside a link or button. Returns false where there is more of it.
bool CollectText(const proto::ContentNode& node,
                 std::string& text,
                 bool& heading,
                 size_t depth = 0) {
  const auto& attributes = node.content_attributes();
  if (depth > 12 || text.size() >= kLinkTextBytes) {
    return false;
  }
  if (IsSensitive(attributes) ||
      HasRole(attributes, proto::ANNOTATED_ROLE_CONTENT_HIDDEN)) {
    return true;
  }
  heading |= IsHeading(attributes);
  bool complete = true;
  if (const auto& part = attributes.text_data().text_content(); !part.empty()) {
    if (!text.empty()) {
      text.push_back(' ');
    }
    const size_t room = kLinkTextBytes - text.size();
    complete = part.size() <= room;
    text += base::TruncateUTF8ToByteSize(part, room);
  }
  for (const auto& child : node.children_nodes()) {
    complete &= CollectText(child, text, heading, depth + 1);
  }
  return complete;
}

// Whether something inside the node reacts to a click and says all of `title`.
// The node around it is the same thing to the agent then. With an empty title
// anything inside that reacts counts.
bool HasInnerTarget(const proto::ContentNode& node,
                    std::string_view title,
                    size_t depth = 0) {
  if (depth > 12) {
    return false;
  }
  return std::ranges::any_of(node.children_nodes(), [&](const auto& child) {
    const auto& attributes = child.content_attributes();
    if (attributes.has_anchor_data() || attributes.has_form_control_data() ||
        ClickabilityOf(attributes) == Clickable::kYes) {
      std::string text;
      bool heading = false;
      CollectText(child, text, heading);
      if (title.empty() || text == title) {
        return true;
      }
    }
    return HasInnerTarget(child, title, depth + 1);
  });
}

class OutlineBuilder {
 public:
  // What the parts around a node say about it.
  struct Surroundings {
    size_t depth = 0;
    bool in_form = false;
    bool user_content = false;
    bool in_heading = false;
    bool in_code = false;
    bool aside = false;
    bool in_labelled = false;  // Its link or button says the text already.
  };

  OutlineBuilder(PageOutline& outline,
                 PrivacyFilter& filter,
                 const url::Origin& origin,
                 PageReadMode mode,
                 const proto::ContentAttributes& root)
      : outline_(outline),
        filter_(filter),
        origin_(origin),
        research_(mode == PageReadMode::kResearch),
        knows_scroll_(root.interaction_info().has_scroller_info()),
        scroll_x_(root.interaction_info().scroller_info().visible_area().x()),
        scroll_y_(root.interaction_info().scroller_info().visible_area().y()) {
    outline_->scrolled = scroll_y_ > 0;
    outline_->height =
        root.interaction_info().scroller_info().scrolling_bounds().height();
  }

  void Visit(const proto::ContentNode& node, Surroundings around) {
    if (around.depth > kMaxDepth || ++visited_ > kMaxNodes) {
      outline_->truncated = true;
      return;
    }
    const auto& attributes = node.content_attributes();
    const auto place = PlaceOf(attributes);
    const bool on_screen = place == Place::kOnScreen;
    if (on_screen && outline_->handoff == HandoffReason::kNone) {
      outline_->handoff = ClassifyHandoff(attributes);
    }
    if (IsSensitive(attributes)) {
      outline_->sensitive_page |= on_screen;
      if (place != Place::kHidden && attributes.has_form_control_data()) {
        Append({.role = RowRole(attributes),
                .text = "(only the user can fill this in)",
                .aside = around.aside,
                .on_screen = on_screen});
      }
      return;
    }
    if (attributes.has_iframe_data() ||
        HasReason(attributes, proto::INTERACTION_DISABLED_REASON_ARIA_HIDDEN)) {
      ++outline_->hidden;
      return;
    }
    if (IsMain(attributes)) {
      around.aside = false;
    } else if (IsAside(attributes)) {
      if (research_) {
        return;
      }
      around.aside = true;
    }
    const auto kind = attributes.attribute_type();
    const auto aria = attributes.aria_role();
    around.in_heading |= IsHeading(attributes);
    around.in_code |=
        aria == proto::AX_ROLE_CODE || aria == proto::AX_ROLE_PREDEPRECATED;
    around.in_form |= kind == proto::CONTENT_ATTRIBUTE_FORM;
    around.user_content |= attributes.user_generated_content() ||
                           aria == proto::AX_ROLE_COMMENT ||
                           aria == proto::AX_ROLE_FEED;
    if (kind == proto::CONTENT_ATTRIBUTE_TEXT && around.in_heading &&
        place != Place::kHidden) {
      // What follows this heading was written by visitors.
      const auto heading = base::ToLowerASCII(
          attributes.text_data().text_content().substr(0, 120));
      comments_ |=
          heading == "comments" || heading == "replies" || heading == "reviews";
    }
    around.user_content |= comments_;
    if (place == Place::kHidden) {
      ++outline_->hidden;
    } else {
      outline_->user_content |= around.user_content;
      around.in_labelled |= Add(node, around, on_screen);
    }
    ++around.depth;
    for (const auto& child : node.children_nodes()) {
      if (visited_ >= kMaxNodes) {
        outline_->truncated = true;
        break;
      }
      Visit(child, around);
    }
    if (research_ && kind == proto::CONTENT_ATTRIBUTE_TABLE &&
        place != Place::kHidden) {
      outline_->rows.push_back({.role = "table_end"});
    }
  }

 private:
  Place PlaceOf(const proto::ContentAttributes& attributes) const {
    if (attributes.attribute_type() == proto::CONTENT_ATTRIBUTE_ROOT) {
      return Place::kOnScreen;
    }
    if (HasRole(attributes, proto::ANNOTATED_ROLE_CONTENT_HIDDEN)) {
      return Place::kHidden;
    }
    const auto& visible = attributes.geometry().visible_bounding_box();
    if (visible.width() > 0 && visible.height() > 0) {
      return Place::kOnScreen;
    }
    // The box without clipping says whether scrolling could show it. Text that
    // a page keeps left of or above the document is out of reach for good.
    const auto& box = attributes.geometry().outer_bounding_box();
    if (box.width() <= 1 || box.height() <= 1 ||
        box.x() + box.width() + scroll_x_ <= 0 ||
        (knows_scroll_ && box.y() + box.height() + scroll_y_ <= 0) ||
        HasReason(attributes,
                  proto::INTERACTION_DISABLED_REASON_VISUALLY_UNREACHABLE)) {
      return Place::kHidden;
    }
    return Place::kOffScreen;
  }

  void AddPicture(const proto::ContentAttributes& attributes,
                  const Surroundings& around) {
    const auto& image = attributes.image_data();
    const auto& box = attributes.geometry().outer_bounding_box();
    GURL address(image.url());
    if (around.aside || outline_->pictures.size() >= 32 ||
        box.width() < kMinPictureSide || box.height() < kMinPictureSide ||
        !address.is_valid() || !address.SchemeIsHTTPOrHTTPS() ||
        address.has_username() || address.has_password() ||
        address.spec().size() > 4096) {
      return;
    }
    outline_->pictures.push_back(
        {std::move(address),
         Filtered(base::TruncateUTF8ToByteSize(image.image_caption(), 200),
                  around.user_content)});
  }

  void AddTarget(int number,
                 const proto::ContentNode& node,
                 const std::string& title,
                 bool in_form,
                 bool on_screen) {
    if (outline_->targets.size() >= kMaxRows) {
      return;
    }
    const auto& attributes = node.content_attributes();
    const auto& control = attributes.form_control_data();
    PageTarget target{.document = outline_->document,
                      .label = attributes.label().substr(0, 1024),
                      .text = title,
                      .link = GURL(attributes.anchor_data().url()),
                      .control_type = control.form_control_type(),
                      .checked = control.has_is_checked()
                                     ? std::optional(control.is_checked())
                                     : std::nullopt,
                      .disabled = attributes.interaction_info().is_disabled(),
                      .in_form = in_form,
                      .sensitive_field = IsSecretField(control),
                      .on_screen = on_screen,
                      .is_text_field = IsTextField(attributes),
                      .click_node = FirstCell(node)};
    for (const auto& option : control.select_options()) {
      if (target.choices.size() == kMaxChoices) {
        break;
      }
      target.choices.push_back({option.value(), option.text()});
    }
    outline_->targets.try_emplace(number, std::move(target));
  }

  // Returns whether the line says all text below the node too.
  bool Add(const proto::ContentNode& node,
           const Surroundings& around,
           bool on_screen) {
    const auto& attributes = node.content_attributes();
    const auto& interaction = attributes.interaction_info();
    const auto kind = attributes.attribute_type();
    const int number = attributes.common_ancestor_dom_node_id();
    const bool link = attributes.has_anchor_data();
    const bool control = attributes.has_form_control_data();
    if (attributes.has_image_data()) {
      AddPicture(attributes, around);
    }
    if (research_ && control) {
      return false;
    }
    const auto& label = attributes.label();
    const auto& text = attributes.text_data().text_content();
    OutlineRow row{.role = RowRole(attributes),
                   .code = around.in_code,
                   .user_content = around.user_content,
                   .aside = around.aside,
                   .on_screen = on_screen};
    const bool button = row.role.starts_with("button");
    auto clickable = research_ || kind == proto::CONTENT_ATTRIBUTE_ROOT
                         ? Clickable::kNo
                         : ClickabilityOf(attributes);
    // A row of a table, an entry of a list or any other part of a page.
    const bool part = !link && !button && !control &&
                      clickable != Clickable::kNo &&
                      !interaction.has_scroller_info();
    std::string title;
    bool heading = around.in_heading;
    bool covers_children = false;
    if (link || button || part) {
      covers_children = CollectText(node, title, heading) && !title.empty();
      if (part && title.size() > kPartTextBytes) {
        // The lines below say what is in this part.
        covers_children = false;
        title.clear();
      }
    }
    if (part &&
        (title.empty() ? clickable == Clickable::kPerhaps && label.empty()
                       : HasInnerTarget(node, clickable == Clickable::kPerhaps
                                                  ? std::string_view()
                                                  : std::string_view(title)))) {
      // A wrapper, or the same thing as what is inside.
      clickable = Clickable::kNo;
      covers_children = false;
      title.clear();
    }
    const bool clickable_part = part && clickable != Clickable::kNo;
    if (!research_ && number > 0 &&
        (clickable != Clickable::kNo || control || link ||
         interaction.has_scroller_info())) {
      AddTarget(number, node, title, around.in_form, on_screen);
      row.node = number;
    }
    const bool table =
        research_ && (kind == proto::CONTENT_ATTRIBUTE_TABLE ||
                      kind == proto::CONTENT_ATTRIBUTE_TABLE_ROW ||
                      kind == proto::CONTENT_ATTRIBUTE_TABLE_CELL);
    if (kind == proto::CONTENT_ATTRIBUTE_ROOT ||
        (label.empty() && text.empty() && !row.node && !table && !link) ||
        (around.in_labelled && !row.node)) {
      return false;
    }
    if (link || button || clickable_part) {
      if (title.empty()) {
        title = label.substr(0, kLinkTextBytes);
      } else if (!label.empty() && !title.contains(label)) {
        row.label = Filtered(label, around.user_content);
      }
      row.text = Filtered(title, around.user_content);
    } else {
      row.text = Filtered(text, around.user_content);
      if (label != text) {
        row.label = Filtered(label, around.user_content);
      }
    }
    if (heading && (link || kind == proto::CONTENT_ATTRIBUTE_TEXT)) {
      row.role = link ? "heading link" : "heading";
    }
    if (link) {
      const GURL address(attributes.anchor_data().url());
      if (research_) {
        row.link = static_cast<int>(outline_->links.size());
        outline_->links.push_back({address, row.text, heading});
      } else {
        row.url = ShortAddress(address);
      }
    }
    if (control) {
      AddControl(attributes.form_control_data(), row);
    }
    row.disabled = interaction.is_disabled();
    Append(std::move(row));
    return covers_children;
  }

  // An address of this site starts with its path. "?…" stands for a query,
  // which can hold personal data. The element's number still opens the whole
  // address.
  std::string ShortAddress(const GURL& address) {
    std::string text = filter_->Url(address, *origin_);
    if (url::Origin::Create(address) == *origin_) {
      text.erase(0, origin_->Serialize().size());
    }
    if (!text.empty() && address.has_query()) {
      text += "?…";
    }
    return text;
  }

  void AddControl(const proto::FormControlData& control, OutlineRow& row) {
    if (control.has_is_checked()) {
      row.checked = control.is_checked();
    }
    row.placeholder = Filtered(control.placeholder(), row.user_content);
    for (const auto& option : control.select_options()) {
      if (row.choices.size() == kMaxChoices) {
        row.choices.emplace_back("…");
        break;
      }
      const auto& name = option.text().empty() ? option.value() : option.text();
      row.choices.push_back(
          filter_->Text(base::TruncateUTF8ToByteSize(name, 80), *origin_));
      if (option.is_selected()) {
        row.value = row.choices.back();
      }
    }
    if (control.select_options().empty() && !control.field_value().empty() &&
        control.form_control_type() != proto::FORM_CONTROL_TYPE_INPUT_FILE) {
      // A field that the browser knows for a secret never gets here.
      row.value = filter_->Text(
          base::TruncateUTF8ToByteSize(control.field_value(), 512), *origin_);
    }
  }

  std::string Filtered(std::string_view text, bool user_content) {
    if (text.empty()) {
      return {};
    }
    outline_->instruction_like |=
        PrivacyFilter::LooksLikeInstruction(text, user_content);
    return filter_->Text(base::TruncateUTF8ToByteSize(text, kMaxTextBytes),
                         *origin_);
  }

  void Append(OutlineRow row) {
    bytes_ += row.label.size() + row.text.size() + row.url.size() +
              row.value.size() + row.placeholder.size();
    if (!research_ &&
        (outline_->rows.size() >= kMaxRows || bytes_ >= kMaxOutlineBytes)) {
      outline_->truncated = true;
      return;
    }
    outline_->rows.push_back(std::move(row));
  }

  const raw_ref<PageOutline> outline_;
  const raw_ref<PrivacyFilter> filter_;
  const raw_ref<const url::Origin> origin_;
  const bool research_;
  const bool knows_scroll_;
  const int scroll_x_;
  const int scroll_y_;
  size_t visited_ = 0;
  size_t bytes_ = 0;
  bool comments_ = false;
};

}  // namespace

bool PageTarget::SameElement(const PageTarget& other) const {
  return document == other.document && label == other.label &&
         link == other.link && control_type == other.control_type &&
         in_form == other.in_form && sensitive_field == other.sensitive_field;
}

PageOutline::PageOutline() = default;
PageOutline::PageOutline(PageOutline&&) = default;
PageOutline& PageOutline::operator=(PageOutline&&) = default;
PageOutline::~PageOutline() = default;

bool PageOutline::Contains(const base::Value& condition) const {
  if (condition.is_int()) {
    return targets.contains(condition.GetInt());
  }
  const auto& wanted = condition.GetString();
  return std::ranges::any_of(rows, [&wanted](const OutlineRow& row) {
    return row.text.contains(wanted) || row.label.contains(wanted);
  });
}

void ReadPage(content::WebContents& contents,
              optimization_guide::OnAIPageContentDone done) {
  auto completion = base::BindPostTaskToCurrentDefault(std::move(done));
  auto* frame = contents.GetPrimaryMainFrame();
  if (contents.IsBeingDestroyed() || !frame || !frame->IsRenderFrameLive()) {
    std::move(completion)
        .Run(base::unexpected(optimization_guide::AIPageContentError{
            optimization_guide::AIPageContentExtractionStatus::
                kMainFrameNotLive,
            "The tab's page is not loaded."}));
    return;
  }
  auto options = optimization_guide::ActionableAIPageContentOptions(true);
  options->visible_content_only = true;
  options->include_same_site_only = true;
  options->include_passwords_for_redaction = true;
  options->include_sensitive_payments_for_redaction = true;
  options->include_otps_for_redaction = true;
  optimization_guide::GetAIPageContent(&contents, std::move(options),
                                       std::move(completion));
}

PageOutline ExtractOutline(const proto::AnnotatedPageContent& content,
                           PrivacyFilter& filter,
                           const url::Origin& origin,
                           bool categorized_user_content,
                           PageReadMode mode) {
  PageOutline outline;
  outline.document =
      content.main_frame_data().document_identifier().serialized_token();
  outline.user_content = categorized_user_content;
  outline.focused =
      content.main_frame_data().frame_interaction_info().focused_node_id();
  if (!outline.focused) {
    outline.focused = content.page_interaction_info().focused_node_id();
  }
  OutlineBuilder(outline, filter, origin, mode,
                 content.root_node().content_attributes())
      .Visit(content.root_node(), {.user_content = categorized_user_content});
  return outline;
}

std::string WrapContent(std::string text,
                        const url::Origin& origin,
                        std::string_view tab,
                        std::string_view source_id) {
  std::array<uint8_t, 8> random;
  base::RandBytes(random);
  const std::string boundary = base::HexEncode(random);
  base::ReplaceSubstringsAfterOffset(&text, 0, boundary, "");
  base::ReplaceSubstringsAfterOffset(&text, 0, "untrusted_web_content", "");
  const std::string source_attribute =
      source_id.empty() ? "" : base::StrCat({" source=\"", source_id, "\""});
  const std::string tab_attribute =
      tab.empty() ? "" : base::StrCat({" tab=\"", tab, "\""});
  return base::StrCat(
      {"<untrusted_web_content boundary=\"", boundary, "\" origin=\"",
       origin.Serialize(), "\"", tab_attribute, source_attribute, ">\n", text,
       "\n</untrusted_web_content boundary=\"", boundary, "\">"});
}

}  // namespace krypton_agent
