#ifndef KRYPTON_UI_ABI_FIND_H_
#define KRYPTON_UI_ABI_FIND_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The bar that searches the page, drawn by the module. The host searches and
 * keeps what each tab looks for; the module draws the bar and reports what the
 * user does. */

typedef enum KrFindOption {
  KR_FIND_MATCH_CASE = 1u << 0,
  KR_FIND_WHOLE_WORD = 1u << 1,
  KR_FIND_REGEX = 1u << 2,       /* the text is a regular expression */
  KR_FIND_IN_SELECTION = 1u << 3 /* only in the text the user selected */
} KrFindOption;

typedef enum KrFindResult {
  KR_FIND_NO_SEARCH = 0, /* nothing to report yet */
  KR_FIND_COUNTED = 1,   /* matches and active are valid */
  KR_FIND_INVALID_PATTERN = 2,
  KR_FIND_NO_SELECTION = 3 /* IN_SELECTION, but nothing was selected */
} KrFindResult;

typedef struct KrFindBar {
  size_t struct_size;
  KrRect area;         /* client DIPs: the page the bar belongs to */
  KrRect active_match; /* client DIPs: keep this visible; empty if none */
  KrStr text;
  /* Changes when the host replaces the text. Otherwise the field keeps what
   * the user typed, which may be newer than text. */
  uint64_t text_serial;
  /* Changes when the bar must take the keyboard and select its text. The bar
   * otherwise opens without taking it. */
  uint64_t focus_serial;
  uint32_t options;   /* KrFindOption */
  uint32_t supported; /* KrFindOption: what this page can be searched with */
  uint32_t result;    /* KrFindResult */
  uint32_t matches;
  uint32_t active; /* from 1; 0 if none is active yet */
  uint32_t reserved;
} KrFindBar;

typedef enum KrFindActionKind {
  KR_FIND_SEARCH = 0, /* the text or the options changed */
  KR_FIND_NEXT = 1,   /* value: 1 skips the matches already in view */
  KR_FIND_PREVIOUS = 2,
  KR_FIND_CLOSE = 3,    /* keep the active match selected */
  KR_FIND_ACTIVATE = 4, /* click the active match, and close */
  KR_FIND_SCROLL = 5,   /* value: KrFindScroll */
  KR_FIND_FOCUS = 6,    /* value: 1 when the bar has the keyboard */
  /* The module can't show the bar after all. The host shows its own. */
  KR_FIND_UNAVAILABLE = 7
} KrFindActionKind;

typedef enum KrFindScroll {
  KR_FIND_SCROLL_PAGE_UP = 0,
  KR_FIND_SCROLL_PAGE_DOWN = 1,
  KR_FIND_SCROLL_START = 2,
  KR_FIND_SCROLL_END = 3
} KrFindScroll;

typedef struct KrFindAction {
  size_t struct_size;
  uint32_t kind;  /* KrFindActionKind */
  uint32_t value;
  uint32_t options; /* KrFindOption: SEARCH, NEXT and PREVIOUS */
  uint32_t reserved;
  KrStr text; /* SEARCH, NEXT and PREVIOUS */
} KrFindAction;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_FIND_H_ */
