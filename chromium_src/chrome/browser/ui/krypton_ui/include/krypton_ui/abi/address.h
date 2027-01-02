#ifndef KRYPTON_UI_ABI_ADDRESS_H_
#define KRYPTON_UI_ABI_ADDRESS_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum KrSuggestionKind {
  KR_SUGGESTION_URL = 0,
  KR_SUGGESTION_SEARCH = 1,
  KR_SUGGESTION_HISTORY = 2,
  KR_SUGGESTION_BOOKMARK = 3,
  KR_SUGGESTION_OPEN_TAB = 4,
  KR_SUGGESTION_BANG = 5,
  KR_SUGGESTION_COMMAND = 6
} KrSuggestionKind;

enum KrSuggestionFlags {
  KR_SUGGESTION_DEFAULT = 1u << 0, /* what Enter picks */
  KR_SUGGESTION_DELETABLE = 1u << 1,
  KR_SUGGESTION_SELECTED = 1u << 2,   /* authoritative omnibox selection */
  KR_SUGGESTION_RICH_IMAGE = 1u << 3, /* larger suggestion image */
  /* Choosing it activates an already open tab; description is the action
     label shown at the row's end rather than after the contents. */
  KR_SUGGESTION_TAB_SWITCH = 1u << 4,
  /* Accepting it finishes the text, as a suggested "!w" does. The field stays
   * open. Sent only while KR_ADDRESS_SHOWS_KEYWORDS is set. */
  KR_SUGGESTION_COMPLETES = 1u << 5,
  /* While this row is selected, Tab starts a search on its site. */
  KR_SUGGESTION_TAB_SEARCHES_SITE = 1u << 6
};

enum KrSuggestionTextStyle {
  KR_SUGGESTION_TEXT_URL = 1u << 0,
  KR_SUGGESTION_TEXT_MATCH = 1u << 1,
  KR_SUGGESTION_TEXT_DIM = 1u << 2,
  KR_SUGGESTION_TEXT_TOOLBELT = 1u << 3
};
typedef struct KrSuggestionClassification {
  size_t struct_size;
  uint32_t offset; /* UTF-16 code units, at a code point boundary */
  uint32_t style;  /* KrSuggestionTextStyle bits */
} KrSuggestionClassification;

typedef struct KrSuggestion {
  size_t struct_size;
  uint32_t kind;  /* KrSuggestionKind */
  uint32_t flags; /* KrSuggestionFlags */
  KrStr contents;
  KrStr description;
  KrImageId icon;
  /* Optional styled-text tail. Borrowed for this call and copied by the UI.
     Old records end after icon. */
  const KrSuggestionClassification* contents_class;
  size_t contents_class_count;
  size_t contents_class_stride;
  const KrSuggestionClassification* description_class;
  size_t description_class_count;
  size_t description_class_stride;
} KrSuggestion;

/* Integration extensions. All pointers are borrowed for the callback only. */
enum KrAddressFlags {
  KR_ADDRESS_OPEN = 1u << 0,
  KR_ADDRESS_FOCUSED = 1u << 1,
  KR_ADDRESS_NEW_TAB = 1u << 2,
  /* The module shows the keyword of a KrAddressEdit. Without this flag the
   * host leaves the field alone while a keyword is in use. */
  KR_ADDRESS_SHOWS_KEYWORDS = 1u << 3,
  /* The field shows a keyword now, so text holds only the words after it. */
  KR_ADDRESS_KEYWORD = 1u << 4,
  /* The field is a chat with the assistant. The state counts as closed then,
   * without text: what the user writes stays in the module until ASK. */
  KR_ADDRESS_CHAT = 1u << 5
};
typedef struct KrAddressState {
  size_t struct_size;
  uint32_t flags;
  uint32_t request_id; /* zero when no suggestions are pending */
  KrStr text;
  /* Optional tail. Offsets count UTF-16 code units. A model update echoes
   * edit_revision and request_id; native text/selection/composition advances
   * the revision. All strings are borrowed during the callback only. */
  uint32_t selection_start;
  uint32_t selection_end;
  uint64_t edit_revision;
  bool composing;
} KrAddressState;

/* Optional dictation extension. Strings are borrowed for this call only.
 * A request identifies one explicit listening session, never a document URL.
 * Results replace the selected address text and cannot accept/navigate it. */
enum KrDictationState {
  KR_DICTATION_IDLE = 0,
  KR_DICTATION_LISTENING = 1,
  KR_DICTATION_NEEDS_MODEL = 2,
  KR_DICTATION_ERROR = 3
};
enum KrDictationFlags { KR_DICTATION_FINAL = 1u << 0 };
typedef struct KrDictationUpdate {
  size_t struct_size;
  uint32_t request_id;
  uint32_t state;
  uint32_t flags;
  KrStr text;
  KrStr error;
} KrDictationUpdate;

typedef struct KrAddressEdit {
  size_t struct_size;
  uint32_t request_id;
  uint64_t edit_revision;
  KrStr text;
  uint32_t selection_start;
  uint32_t selection_end;
  /* Optional. The site that the words are searched on, picked with a keyword
   * such as "!w". The module shows its icon and name in place of the search
   * icon. An empty name means that no keyword is in use. */
  KrStr keyword_name;
  KrImageId keyword_icon; /* 0: draw a neutral one */
} KrAddressEdit;

enum KrAddressKey {
  KR_ADDRESS_KEY_UP,
  KR_ADDRESS_KEY_DOWN,
  KR_ADDRESS_KEY_PAGE_UP,
  KR_ADDRESS_KEY_PAGE_DOWN,
  KR_ADDRESS_KEY_TAB,
  KR_ADDRESS_KEY_ESCAPE,
  KR_ADDRESS_KEY_DELETE_MATCH,
  KR_ADDRESS_KEY_CONTROL,
  /* Backspace at the start of a field that shows a keyword. The host drops the
   * keyword and keeps the words. */
  KR_ADDRESS_KEY_BACKSPACE
};
enum KrAddressKeyModifiers {
  KR_ADDRESS_KEY_SHIFT = 1u << 0,
  KR_ADDRESS_KEY_CTRL = 1u << 1
};

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_ADDRESS_H_ */
