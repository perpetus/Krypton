// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_DIALOG_RECORD_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_DIALOG_RECORD_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "base/functional/function_ref.h"
#include "krypton_ui/abi/core/types.h"
#include "ui/gfx/geometry/rect.h"

struct KrDialogAction;
struct KrShellUI;

namespace ui {
class ImageModel;
}
namespace views {
class BubbleDialogModelHost;
}

namespace krypton_ui {

// A dialog as the module draws it: KrDialog with its text owned.
struct DialogRecord {
  struct Span {
    size_t start = 0;  // UTF-8 bytes, like `length`.
    size_t length = 0;
    uint32_t flags = 0;  // KrDialogSpanFlags
    std::string accessible_name;

    friend bool operator==(const Span&, const Span&) = default;
  };

  struct Field {
    Field();
    Field(const Field&);
    Field(Field&&);
    Field& operator=(const Field&);
    Field& operator=(Field&&);
    ~Field();

    uint64_t id = 0;
    uint32_t kind = 0;   // KrDialogFieldKind
    uint32_t flags = 0;  // KrDialogFieldFlags
    std::string heading;
    std::string label;
    std::string value;
    std::string accessible_name;
    KrImageId icon = 0;
    std::vector<Span> spans;
    std::vector<std::string> choices;
    size_t selected = 0;

    friend bool operator==(const Field&, const Field&) = default;
  };

  struct Button {
    uint32_t role = 0;   // KrDialogButtonRole
    uint32_t flags = 0;  // KrDialogButtonFlags
    std::string label;
    std::string accessible_name;

    friend bool operator==(const Button&, const Button&) = default;
  };

  DialogRecord();
  DialogRecord(const DialogRecord&);
  DialogRecord(DialogRecord&&);
  DialogRecord& operator=(const DialogRecord&);
  DialogRecord& operator=(DialogRecord&&);
  ~DialogRecord();

  uint32_t placement = 0;  // KrDialogPlacement
  uint32_t flags = 0;      // KrDialogFlags
  gfx::Rect area;
  std::string title;
  std::string accessible_title;
  std::string subtitle;
  KrImageId icon = 0;
  std::vector<Field> fields;
  std::vector<Button> buttons;
  uint64_t initial_focus = 0;

  friend bool operator==(const DialogRecord&, const DialogRecord&) = default;
};

// What the user did, copied from KrDialogAction.
struct DialogAction {
  uint64_t field = 0;
  uint32_t kind = 0;  // KrDialogActionKind
  uint32_t value = 0;
  std::string text;
};

// Whether a DialogRecord can hold everything in the dialog. A picture or a
// control of the caller's own can't be described.
[[nodiscard]] bool CanDescribeDialog(views::BubbleDialogModelHost& host);

// `icon` turns an image into one that the module holds. `dark` picks between a
// dialog's two icons. Leaves `placement`, `area` and KR_DIALOG_TAKE_FOCUS to
// the caller.
[[nodiscard]] DialogRecord DescribeDialog(
    views::BubbleDialogModelHost& host,
    bool dark,
    base::FunctionRef<KrImageId(const ui::ImageModel&)> icon);

[[nodiscard]] KrResult ShowDialogRecord(const KrShellUI& module,
                                        KrDialogId id,
                                        const DialogRecord& record);

// Does what the dialog's own controls would do. An action that no longer fits
// the dialog does nothing. May destroy `host`.
void PerformDialogAction(views::BubbleDialogModelHost& host,
                         const DialogAction& action);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_DIALOG_RECORD_H_
