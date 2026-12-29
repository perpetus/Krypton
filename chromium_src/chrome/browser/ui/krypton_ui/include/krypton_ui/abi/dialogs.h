#ifndef KRYPTON_UI_ABI_DIALOGS_H_
#define KRYPTON_UI_ABI_DIALOGS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The browser's own messages and questions, drawn by the module. The host
 * keeps the dialog and its rules; the module draws it and reports what the
 * user does. */

typedef enum KrDialogPlacement {
  KR_DIALOG_ANCHORED = 0, /* a card beside area; the user may ignore it */
  KR_DIALOG_PAGE = 1,     /* covers the page, in area, until it's answered;
                             the host dims it */
  KR_DIALOG_WINDOW = 2    /* covers the whole window until it's answered */
} KrDialogPlacement;

typedef enum KrDialogFlags {
  KR_DIALOG_ALERT = 1u << 0, /* announce the text as soon as it opens */
  KR_DIALOG_CLOSE_BUTTON = 1u << 1,
  KR_DIALOG_CLOSE_ON_ESCAPE = 1u << 2,
  KR_DIALOG_CLOSE_ON_OUTSIDE_PRESS = 1u << 3,
  /* Take the keyboard on opening, and again when an update adds the flag.
   * Without it, only a press in the dialog takes the keyboard. */
  KR_DIALOG_TAKE_FOCUS = 1u << 4
} KrDialogFlags;

typedef enum KrDialogFieldKind {
  KR_DIALOG_FIELD_PARAGRAPH = 0,
  KR_DIALOG_FIELD_CHECKBOX = 1,
  KR_DIALOG_FIELD_CHOICE = 2, /* one of choices, in a drop-down */
  KR_DIALOG_FIELD_TEXT = 3,   /* a one-line editor */
  KR_DIALOG_FIELD_COMMAND = 4, /* a row that acts at once */
  KR_DIALOG_FIELD_SEPARATOR = 5
} KrDialogFieldKind;

typedef enum KrDialogFieldFlags {
  KR_DIALOG_FIELD_DISABLED = 1u << 0,
  KR_DIALOG_FIELD_CHECKED = 1u << 1,
  KR_DIALOG_FIELD_SECONDARY = 1u << 2, /* quieter text */
  KR_DIALOG_FIELD_FOOTNOTE = 1u << 3   /* below the commands */
} KrDialogFieldFlags;

typedef enum KrDialogSpanFlags {
  KR_DIALOG_SPAN_EMPHASIZED = 1u << 0,
  KR_DIALOG_SPAN_LINK = 1u << 1
} KrDialogSpanFlags;

/* A styled part of a field's label, in UTF-8 bytes. Spans are ordered and
 * don't overlap. */
typedef struct KrDialogSpan {
  size_t struct_size;
  size_t start;
  size_t length;
  uint32_t flags; /* KrDialogSpanFlags */
  uint32_t reserved;
  KrStr accessible_name; /* a link's name; empty uses its text */
} KrDialogSpan;

/* An update can't change what a field of an open dialog holds: the user's
 * answer stays. */
typedef struct KrDialogField {
  size_t struct_size;
  uint64_t id; /* nonzero, and stable while the dialog is open */
  uint32_t kind;  /* KrDialogFieldKind */
  uint32_t flags; /* KrDialogFieldFlags */
  KrStr heading;  /* above a paragraph */
  KrStr label;
  KrStr value; /* TEXT: what the editor holds */
  KrStr accessible_name;
  KrImageId icon;
  const KrDialogSpan* spans;
  size_t span_count;
  size_t span_size;
  const KrStr* choices;
  size_t choice_count;
  size_t selected; /* an index into choices */
} KrDialogField;

typedef enum KrDialogButtonRole {
  KR_DIALOG_BUTTON_ACCEPT = 0,
  KR_DIALOG_BUTTON_CANCEL = 1,
  KR_DIALOG_BUTTON_EXTRA = 2 /* set apart from the other two */
} KrDialogButtonRole;

typedef enum KrDialogButtonFlags {
  KR_DIALOG_BUTTON_DISABLED = 1u << 0,
  KR_DIALOG_BUTTON_PROMINENT = 1u << 1,
  KR_DIALOG_BUTTON_DEFAULT = 1u << 2, /* Enter presses it */
  KR_DIALOG_BUTTON_LINK = 1u << 3     /* EXTRA only: opens a page */
} KrDialogButtonFlags;

typedef struct KrDialogButton {
  size_t struct_size;
  uint32_t role;  /* KrDialogButtonRole, each at most once */
  uint32_t flags; /* KrDialogButtonFlags */
  KrStr label;
  KrStr accessible_name;
} KrDialogButton;

typedef struct KrDialog {
  size_t struct_size;
  KrDialogId id;
  uint32_t placement; /* KrDialogPlacement */
  uint32_t flags;     /* KrDialogFlags */
  KrRect area; /* client DIPs: the anchor or the page; unused for WINDOW */
  KrStr title;
  KrStr accessible_title;
  KrStr subtitle;
  KrImageId icon;
  const KrDialogField* fields;
  size_t field_count;
  size_t field_size;
  const KrDialogButton* buttons;
  size_t button_count;
  size_t button_size;
  uint64_t initial_focus; /* a field; 0 leaves the choice to the module */
} KrDialog;

typedef enum KrDialogActionKind {
  KR_DIALOG_ACCEPT = 0,
  KR_DIALOG_CANCEL = 1,
  KR_DIALOG_EXTRA = 2,
  KR_DIALOG_CLOSE = 3, /* the close button */
  KR_DIALOG_ESCAPE = 4,
  KR_DIALOG_OUTSIDE_PRESS = 5,
  KR_DIALOG_SET_CHECKED = 6, /* field, value: 0 or 1 */
  KR_DIALOG_SELECT = 7,      /* field, value: an index into choices */
  KR_DIALOG_SET_TEXT = 8,    /* field, text */
  KR_DIALOG_ACTIVATE = 9,    /* field: a COMMAND */
  KR_DIALOG_OPEN_LINK = 10,  /* field, value: an index into spans */
  /* The module can't show this dialog after all. The host shows its own. */
  KR_DIALOG_UNAVAILABLE = 11
} KrDialogActionKind;

typedef struct KrDialogAction {
  size_t struct_size;
  KrDialogId dialog;
  uint64_t field;
  uint32_t kind; /* KrDialogActionKind */
  uint32_t value;
  KrStr text;
} KrDialogAction;

typedef enum KrDialogStyleFlags {
  KR_DIALOG_STYLE_DARK = 1u << 0
} KrDialogStyleFlags;

/* How the module draws dialogs, for the ones the host still draws itself. The
 * colors are opaque. */
typedef struct KrDialogStyle {
  size_t struct_size;
  uint32_t flags; /* KrDialogStyleFlags */
  KrColor background;
  KrColor text;
  KrColor secondary_text;
  KrColor border;
  KrColor separator;
  KrColor button;
  KrColor button_hover;
  KrColor button_border;
  KrColor field;
  KrColor field_border;
  KrColor accent; /* prominent buttons, checked boxes and focus rings */
  KrColor accent_text;
  KrColor link;
  float dialog_radius; /* DIPs */
  float button_radius;
} KrDialogStyle;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_DIALOGS_H_ */
