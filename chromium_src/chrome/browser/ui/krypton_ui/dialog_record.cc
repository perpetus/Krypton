// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/dialog_record.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "base/strings/utf_string_conversions.h"
#include "krypton_ui/abi.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/combobox_model.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"
#include "ui/base/models/dialog_model_host.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/mojom/ui_base_types.mojom.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/widget/widget.h"

namespace krypton_ui {
namespace {

// Fields are identified by their address, so no field can have this one.
constexpr uint64_t kFootnoteId = 1;

// The keys that let this file act as the dialog's host.
struct HostKey : ui::DialogModelHost {
  using ui::DialogModelHost::GetPassKey;
};
struct FieldKey : ui::DialogModelFieldHost {
  using ui::DialogModelFieldHost::GetPassKey;
};

// A label's text, and where each of its replacements went. `parts` indexes the
// label's replacements, in the order of the text.
struct LabelText {
  std::u16string text;
  std::vector<std::pair<size_t, size_t>> parts;  // Offset, replacement.
};

LabelText Expand(const ui::DialogModelLabel& label) {
  LabelText result;
  const auto& replacements = label.replacements();
  if (replacements.empty()) {
    result.text = label.GetString();
    return result;
  }
  std::vector<std::u16string> strings;
  strings.reserve(replacements.size());
  for (const auto& replacement : replacements) {
    strings.push_back(replacement.text());
  }
  std::vector<size_t> offsets;
  result.text =
      l10n_util::GetStringFUTF16(label.message_id(), strings, &offsets);
  for (size_t i = 0; i < std::min(offsets.size(), replacements.size()); ++i) {
    const auto& replacement = replacements[i];
    if (!replacement.text().empty() &&
        (replacement.callback() || replacement.is_emphasized())) {
      result.parts.emplace_back(offsets[i], i);
    }
  }
  std::ranges::sort(result.parts);
  return result;
}

void DescribeLabel(const ui::DialogModelLabel& label,
                   DialogRecord::Field& field) {
  const auto expanded = Expand(label);
  const std::u16string_view text = expanded.text;
  field.label = base::UTF16ToUTF8(text);
  if (label.is_secondary()) {
    field.flags |= KR_DIALOG_FIELD_SECONDARY;
  }
  for (const auto& [offset, index] : expanded.parts) {
    const auto& replacement = label.replacements()[index];
    DialogRecord::Span span;
    span.start = base::UTF16ToUTF8(text.substr(0, offset)).size();
    span.length = base::UTF16ToUTF8(replacement.text()).size();
    if (replacement.callback()) {
      span.flags |= KR_DIALOG_SPAN_LINK;
    }
    if (replacement.is_emphasized()) {
      span.flags |= KR_DIALOG_SPAN_EMPHASIZED;
    }
    span.accessible_name =
        base::UTF16ToUTF8(replacement.accessible_name().value_or(u""));
    field.spans.push_back(std::move(span));
  }
}

uint64_t FieldId(const ui::DialogModelField& field) {
  return reinterpret_cast<uintptr_t>(&field);
}

ui::DialogModelField* FindField(ui::DialogModel& model, uint64_t id) {
  for (const auto& field : model.contents()->fields()) {
    if (FieldId(*field) == id && field->is_visible()) {
      return field.get();
    }
  }
  return nullptr;
}

const ui::DialogModelLabel* LabelOf(ui::DialogModel& model, uint64_t id) {
  if (id == kFootnoteId) {
    return model.footnote_label() ? &*model.footnote_label() : nullptr;
  }
  auto* field = FindField(model, id);
  if (!field) {
    return nullptr;
  }
  switch (field->type()) {
    case ui::DialogModelField::kParagraph:
      return &field->AsParagraph()->label();
    case ui::DialogModelField::kCheckbox:
      return &field->AsCheckbox()->label();
    default:
      return nullptr;
  }
}

DialogRecord::Field DescribeField(
    ui::DialogModelField& field,
    base::FunctionRef<KrImageId(const ui::ImageModel&)> icon) {
  DialogRecord::Field result;
  result.id = FieldId(field);
  switch (field.type()) {
    case ui::DialogModelField::kParagraph:
      result.kind = KR_DIALOG_FIELD_PARAGRAPH;
      result.heading = base::UTF16ToUTF8(field.AsParagraph()->header());
      DescribeLabel(field.AsParagraph()->label(), result);
      break;
    case ui::DialogModelField::kCheckbox:
      result.kind = KR_DIALOG_FIELD_CHECKBOX;
      if (field.AsCheckbox()->is_checked()) {
        result.flags |= KR_DIALOG_FIELD_CHECKED;
      }
      DescribeLabel(field.AsCheckbox()->label(), result);
      break;
    case ui::DialogModelField::kCombobox: {
      auto* choice = field.AsCombobox();
      const auto* options = choice->combobox_model();
      result.kind = KR_DIALOG_FIELD_CHOICE;
      result.label = base::UTF16ToUTF8(choice->label());
      result.accessible_name = base::UTF16ToUTF8(choice->accessible_name());
      for (size_t i = 0; i < options->GetItemCount(); ++i) {
        result.choices.push_back(base::UTF16ToUTF8(options->GetItemAt(i)));
      }
      result.selected = choice->selected_index();
      break;
    }
    case ui::DialogModelField::kTextfield: {
      const auto* editor = field.AsTextfield();
      result.kind = KR_DIALOG_FIELD_TEXT;
      result.label = base::UTF16ToUTF8(editor->label());
      result.value = base::UTF16ToUTF8(editor->text());
      result.accessible_name = base::UTF16ToUTF8(editor->accessible_name());
      break;
    }
    case ui::DialogModelField::kMenuItem: {
      const auto* item = field.AsMenuItem();
      result.kind = KR_DIALOG_FIELD_COMMAND;
      result.label = base::UTF16ToUTF8(item->label());
      result.icon = icon(item->icon());
      if (!item->is_enabled()) {
        result.flags |= KR_DIALOG_FIELD_DISABLED;
      }
      break;
    }
    default:
      result.kind = KR_DIALOG_FIELD_SEPARATOR;
      break;
  }
  return result;
}

DialogRecord::Button DescribeButton(const views::BubbleDialogModelHost& host,
                                    ui::mojom::DialogButton button,
                                    uint32_t role) {
  DialogRecord::Button result;
  result.role = role;
  result.label = base::UTF16ToUTF8(host.GetDialogButtonLabel(button));
  if (!host.IsDialogButtonEnabled(button)) {
    result.flags |= KR_DIALOG_BUTTON_DISABLED;
  }
  if (host.GetDialogButtonStyle(button) == ui::ButtonStyle::kProminent) {
    result.flags |= KR_DIALOG_BUTTON_PROMINENT;
  }
  if (host.GetIsDefault(button)) {
    result.flags |= KR_DIALOG_BUTTON_DEFAULT;
  }
  return result;
}

bool HasButton(const views::BubbleDialogModelHost& host,
               ui::mojom::DialogButton button) {
  return (host.buttons() & static_cast<int>(button)) != 0;
}

void DescribeButtons(views::BubbleDialogModelHost& host, DialogRecord& record) {
  if (HasButton(host, ui::mojom::DialogButton::kOk)) {
    record.buttons.push_back(DescribeButton(host, ui::mojom::DialogButton::kOk,
                                            KR_DIALOG_BUTTON_ACCEPT));
  }
  if (HasButton(host, ui::mojom::DialogButton::kCancel)) {
    record.buttons.push_back(DescribeButton(
        host, ui::mojom::DialogButton::kCancel, KR_DIALOG_BUTTON_CANCEL));
  }
  DialogRecord::Button extra;
  extra.role = KR_DIALOG_BUTTON_EXTRA;
  if (const auto* button = host.model()->extra_button(HostKey::GetPassKey())) {
    if (!button->is_visible()) {
      return;
    }
    extra.label = base::UTF16ToUTF8(button->label());
    if (!button->is_enabled()) {
      extra.flags |= KR_DIALOG_BUTTON_DISABLED;
    }
    if (button->style() == ui::ButtonStyle::kProminent) {
      extra.flags |= KR_DIALOG_BUTTON_PROMINENT;
    }
  } else if (const auto* link =
                 host.model()->extra_link(HostKey::GetPassKey())) {
    extra.flags |= KR_DIALOG_BUTTON_LINK;
    extra.label = base::UTF16ToUTF8(link->text());
    extra.accessible_name =
        base::UTF16ToUTF8(link->accessible_name().value_or(u""));
  } else {
    return;
  }
  record.buttons.push_back(std::move(extra));
}

KrStr Borrow(std::string_view text) {
  return {text.data(), text.size()};
}

ui::MouseEvent Click() {
  return ui::MouseEvent(ui::EventType::kMouseReleased, gfx::PointF(),
                        gfx::PointF(), ui::EventTimeForNow(),
                        ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON);
}

void PressExtraButton(ui::DialogModel& model) {
  const auto key = HostKey::GetPassKey();
  if (auto* button = model.extra_button(key)) {
    if (button->is_visible() && button->is_enabled()) {
      button->OnPressed(key, Click());
    }
  } else if (const auto* link = model.extra_link(key)) {
    // Outlives a dialog that the link closes.
    const auto open = *link->callback();
    open.Run(Click());
  }
}

void OpenLink(ui::DialogModel& model, const DialogAction& action) {
  const auto* label = LabelOf(model, action.field);
  if (!label) {
    return;
  }
  const auto parts = Expand(*label).parts;
  if (action.value >= parts.size()) {
    return;
  }
  if (const auto open =
          label->replacements()[parts[action.value].second].callback()) {
    open->Run(Click());
  }
}

void ChangeField(ui::DialogModel& model, const DialogAction& action) {
  auto* field = FindField(model, action.field);
  if (!field) {
    return;
  }
  const auto key = FieldKey::GetPassKey();
  if (action.kind == KR_DIALOG_SET_CHECKED &&
      field->type() == ui::DialogModelField::kCheckbox) {
    field->AsCheckbox()->OnChecked(key, action.value != 0);
  } else if (action.kind == KR_DIALOG_SET_TEXT &&
             field->type() == ui::DialogModelField::kTextfield) {
    field->AsTextfield()->OnTextChanged(key, base::UTF8ToUTF16(action.text));
  } else if (action.kind == KR_DIALOG_SELECT &&
             field->type() == ui::DialogModelField::kCombobox) {
    auto* choice = field->AsCombobox();
    if (action.value < choice->combobox_model()->GetItemCount()) {
      choice->OnSelectedIndexChanged(key, action.value);
      choice->OnPerformAction(key);
    }
  } else if (action.kind == KR_DIALOG_ACTIVATE &&
             field->type() == ui::DialogModelField::kMenuItem) {
    if (field->AsMenuItem()->is_enabled()) {
      field->AsMenuItem()->OnActivated(key, ui::EF_NONE);
    }
  }
}

}  // namespace

DialogRecord::Field::Field() = default;
DialogRecord::Field::Field(const Field&) = default;
DialogRecord::Field::Field(Field&&) = default;
DialogRecord::Field& DialogRecord::Field::operator=(const Field&) = default;
DialogRecord::Field& DialogRecord::Field::operator=(Field&&) = default;
DialogRecord::Field::~Field() = default;

DialogRecord::DialogRecord() = default;
DialogRecord::DialogRecord(const DialogRecord&) = default;
DialogRecord::DialogRecord(DialogRecord&&) = default;
DialogRecord& DialogRecord::operator=(const DialogRecord&) = default;
DialogRecord& DialogRecord::operator=(DialogRecord&&) = default;
DialogRecord::~DialogRecord() = default;

bool CanDescribeDialog(views::BubbleDialogModelHost& host) {
  auto* model = host.model();
  const auto key = HostKey::GetPassKey();
  if (!model || !model->banner(key).IsEmpty() ||
      !model->main_image(key).IsEmpty()) {
    return false;
  }
  return std::ranges::all_of(
      model->contents()->fields(), [](const auto& field) {
        switch (field->type()) {
          case ui::DialogModelField::kParagraph:
          case ui::DialogModelField::kCheckbox:
          case ui::DialogModelField::kTextfield:
          case ui::DialogModelField::kMenuItem:
          case ui::DialogModelField::kSeparator:
            return true;
          case ui::DialogModelField::kCombobox: {
            const auto* options = field->AsCombobox()->combobox_model();
            for (size_t i = 0; i < options->GetItemCount(); ++i) {
              if (options->IsItemSeparatorAt(i)) {
                return false;
              }
            }
            return true;
          }
          default:
            return false;
        }
      });
}

DialogRecord DescribeDialog(
    views::BubbleDialogModelHost& host,
    bool dark,
    base::FunctionRef<KrImageId(const ui::ImageModel&)> icon) {
  auto& model = *host.model();
  const auto key = HostKey::GetPassKey();
  DialogRecord record;
  if (model.is_alert_dialog(key)) {
    record.flags |= KR_DIALOG_ALERT;
  }
  if (host.ShouldShowCloseButton()) {
    record.flags |= KR_DIALOG_CLOSE_BUTTON;
  }
  if (model.close_on_escape(key)) {
    record.flags |= KR_DIALOG_CLOSE_ON_ESCAPE;
  }
  if (host.GetModalType() == ui::mojom::ModalType::kNone &&
      host.ShouldCloseOnDeactivate()) {
    record.flags |= KR_DIALOG_CLOSE_ON_OUTSIDE_PRESS;
  }
  if (host.ShouldShowWindowTitle()) {
    record.title = base::UTF16ToUTF8(host.GetWindowTitle());
  }
  record.accessible_title = base::UTF16ToUTF8(host.GetAccessibleWindowTitle());
  record.subtitle = base::UTF16ToUTF8(host.GetSubtitle());
  const auto& dark_icon = model.dark_mode_icon(key);
  record.icon =
      icon(dark && !dark_icon.IsEmpty() ? dark_icon : model.icon(key));

  const auto focused = model.initially_focused_field(key);
  for (const auto& field : model.contents()->fields()) {
    if (!field->is_visible()) {
      continue;
    }
    record.fields.push_back(DescribeField(*field, icon));
    if (focused && field->id() == focused) {
      record.initial_focus = record.fields.back().id;
    }
  }
  if (const auto& footnote = model.footnote_label()) {
    DialogRecord::Field field;
    field.id = kFootnoteId;
    field.kind = KR_DIALOG_FIELD_PARAGRAPH;
    field.flags = KR_DIALOG_FIELD_FOOTNOTE;
    DescribeLabel(*footnote, field);
    record.fields.push_back(std::move(field));
  }
  DescribeButtons(host, record);
  return record;
}

KrResult ShowDialogRecord(const KrShellUI& module,
                          KrDialogId id,
                          const DialogRecord& record) {
  // Reserved first: the fields below keep pointers into these.
  size_t span_count = 0;
  size_t choice_count = 0;
  for (const auto& field : record.fields) {
    span_count += field.spans.size();
    choice_count += field.choices.size();
  }
  std::vector<KrDialogSpan> spans;
  spans.reserve(span_count);
  std::vector<KrStr> choices;
  choices.reserve(choice_count);

  std::vector<KrDialogField> fields;
  fields.reserve(record.fields.size());
  for (const auto& field : record.fields) {
    KrDialogField value{};
    value.struct_size = sizeof(value);
    value.id = field.id;
    value.kind = field.kind;
    value.flags = field.flags;
    value.heading = Borrow(field.heading);
    value.label = Borrow(field.label);
    value.value = Borrow(field.value);
    value.accessible_name = Borrow(field.accessible_name);
    value.icon = field.icon;
    value.span_size = sizeof(KrDialogSpan);
    value.span_count = field.spans.size();
    if (!field.spans.empty()) {
      const size_t first = spans.size();
      for (const auto& span : field.spans) {
        spans.push_back({sizeof(KrDialogSpan), span.start, span.length,
                         span.flags, 0, Borrow(span.accessible_name)});
      }
      value.spans = &spans[first];
    }
    value.choice_count = field.choices.size();
    if (!field.choices.empty()) {
      const size_t first = choices.size();
      for (const auto& choice : field.choices) {
        choices.push_back(Borrow(choice));
      }
      value.choices = &choices[first];
    }
    value.selected = field.selected;
    fields.push_back(value);
  }

  std::vector<KrDialogButton> buttons;
  buttons.reserve(record.buttons.size());
  for (const auto& button : record.buttons) {
    buttons.push_back({sizeof(KrDialogButton), button.role, button.flags,
                       Borrow(button.label), Borrow(button.accessible_name)});
  }

  KrDialog dialog{};
  dialog.struct_size = sizeof(dialog);
  dialog.id = id;
  dialog.placement = record.placement;
  dialog.flags = record.flags;
  dialog.area = {static_cast<float>(record.area.x()),
                 static_cast<float>(record.area.y()),
                 static_cast<float>(record.area.width()),
                 static_cast<float>(record.area.height())};
  dialog.title = Borrow(record.title);
  dialog.accessible_title = Borrow(record.accessible_title);
  dialog.subtitle = Borrow(record.subtitle);
  dialog.icon = record.icon;
  dialog.fields = fields.data();
  dialog.field_count = fields.size();
  dialog.field_size = sizeof(KrDialogField);
  dialog.buttons = buttons.data();
  dialog.button_count = buttons.size();
  dialog.button_size = sizeof(KrDialogButton);
  dialog.initial_focus = record.initial_focus;
  return module.show_dialog(module.self, &dialog);
}

void PerformDialogAction(views::BubbleDialogModelHost& host,
                         const DialogAction& action) {
  auto* model = host.model();
  auto* widget = host.GetWidget();
  if (!model || !widget || widget->IsClosed()) {
    return;
  }
  switch (action.kind) {
    case KR_DIALOG_ACCEPT:
      if (HasButton(host, ui::mojom::DialogButton::kOk) &&
          host.IsDialogButtonEnabled(ui::mojom::DialogButton::kOk)) {
        host.AcceptDialog();
      }
      return;
    case KR_DIALOG_CANCEL:
      if (HasButton(host, ui::mojom::DialogButton::kCancel) &&
          host.IsDialogButtonEnabled(ui::mojom::DialogButton::kCancel)) {
        host.CancelDialog();
      }
      return;
    case KR_DIALOG_EXTRA:
      PressExtraButton(*model);
      return;
    case KR_DIALOG_CLOSE:
      widget->CloseWithReason(views::Widget::ClosedReason::kCloseButtonClicked);
      return;
    case KR_DIALOG_ESCAPE:
      widget->CloseWithReason(views::Widget::ClosedReason::kEscKeyPressed);
      return;
    case KR_DIALOG_OUTSIDE_PRESS:
      if (host.ShouldCloseOnDeactivate()) {
        widget->CloseWithReason(views::Widget::ClosedReason::kLostFocus);
      }
      return;
    case KR_DIALOG_OPEN_LINK:
      OpenLink(*model, action);
      return;
    default:
      ChangeField(*model, action);
      return;
  }
}

}  // namespace krypton_ui
