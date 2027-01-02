#ifndef KRYPTON_UI_ABI_AGENT_H_
#define KRYPTON_UI_ABI_AGENT_H_

#include "krypton_ui/abi/core/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ----------------------------------------------------------- agent -- */

/* Optional Krypton Agent panel. The host owns every record and publishes
 * changes incrementally; the module owns only presentation (open state, the
 * provider and model picker selection, the history filter and its layout).
 * Records are copied during each call. Ids are host-assigned, nonzero and
 * stable for the life of the window. Removing an unknown id returns
 * KR_ERR_INVALID_ARGUMENT. The transcript is host content that the host
 * places in the bounds reported through set_agent_chat_bounds; every other
 * control is native. */

typedef enum KrAgentAvailability {
  KR_AGENT_OFF = 0,        /* the AI agent privacy feature is off */
  KR_AGENT_INSTALLING = 1, /* the component is downloading or verifying */
  KR_AGENT_READY = 2,
  KR_AGENT_UNAVAILABLE = 3 /* installation failed; error says why */
} KrAgentAvailability;
typedef enum KrAgentStatus {
  KR_AGENT_IDLE = 0, /* no live session */
  KR_AGENT_STARTING = 1,
  KR_AGENT_RUNNING = 2,
  KR_AGENT_WAITING = 3, /* waiting for the user, e.g. on a request */
  KR_AGENT_STOPPED = 4,
  KR_AGENT_FAILED = 5
} KrAgentStatus;
typedef enum KrAgentNavigationPermission {
  KR_AGENT_NAVIGATION_UNAVAILABLE = 0,
  KR_AGENT_NAVIGATION_ASK = 1,
  KR_AGENT_NAVIGATION_ALLOW = 2,
  KR_AGENT_NAVIGATION_BLOCK = 3
} KrAgentNavigationPermission;
enum KrAgentStateFlags {
  KR_AGENT_HISTORY_ENABLED = 1u << 0,  /* this profile saves sessions */
  KR_AGENT_CAN_START = 1u << 1,        /* the active tab can host a session */
  KR_AGENT_TRANSCRIPT = 1u << 2,       /* a transcript is ready to place */
  KR_AGENT_SAVED_TRANSCRIPT = 1u << 3, /* it shows a saved, read-only session */
  KR_AGENT_COMPONENT_UPDATE = 1u << 4, /* "Update AI component" applies */
  KR_AGENT_COMPONENT_VERIFYING = 1u << 5,
  KR_AGENT_SUGGESTS_PROMPTS = 1u << 6,   /* offers what to ask next */
  KR_AGENT_SUGGESTS_HAND_OVER = 1u << 7, /* may offer a hand-over by itself */
  KR_AGENT_ACCEPTS_PROGRAMS = 1u << 8,   /* programs can ask to connect */
  /* The next new tab starts with a chat. It follows KR_SETTING_NEW_TAB_START,
   * and KR_ADDRESS_CHAT where that is the last used one. */
  KR_AGENT_NEW_TAB_CHAT = 1u << 9
};
/* When answers come with cards, drawings and pictures. */
typedef enum KrAgentVisualAnswers {
  KR_AGENT_VISUALS_AUTOMATIC = 0,
  KR_AGENT_VISUALS_ON_REQUEST = 1,
  KR_AGENT_VISUALS_OFF = 2
} KrAgentVisualAnswers;
/* How much a chat may do before it asks. The host enforces it at every step. */
typedef enum KrAgentPermissionLevel {
  KR_AGENT_PERMISSION_UNAVAILABLE = 0, /* the host has no levels */
  KR_AGENT_PERMISSION_READ_ONLY = 1,
  KR_AGENT_PERMISSION_ASK_FIRST = 2,
  KR_AGENT_PERMISSION_AUTO = 3, /* asks before what can't be undone */
  KR_AGENT_PERMISSION_FULL_ACCESS = 4
} KrAgentPermissionLevel;
/* Light and dark follow the window theme sent through set_window_theme. */
typedef struct KrAgentState {
  size_t struct_size;
  uint32_t availability;      /* KrAgentAvailability */
  uint32_t status;            /* KrAgentStatus */
  uint32_t flags;             /* KrAgentStateFlags */
  int32_t component_progress; /* 0-100 while downloading, otherwise -1 */
  KrPrivacyFeatureId privacy_feature; /* the opt-in row; 0 when unknown */
  KrAgentProviderId provider;         /* the live or shown session's instance */
  KrAgentRecordId session;            /* the shown session record; 0 for none */
  uint32_t archive_after_days;        /* 0 means never */
  uint32_t delete_after_days;         /* 0 means never */
  KrStr model;
  KrStr title;  /* the shown session's title */
  KrStr notice; /* in-session warning, e.g. a page with user content */
  KrStr error;
  KrStr component_version; /* installed version; empty when none */
  KrStr user_content_warning;
  uint32_t navigation_permission; /* KrAgentNavigationPermission */
  KrTabId context_tab;            /* tab attached to the next message, or 0 */
  /* Appended: the user's last choice in this profile, for the next chat. No
   * provider means that nothing was chosen yet. */
  KrAgentProviderId next_provider;
  KrStr next_model;
  KrStr next_reasoning;    /* a KrAgentChoice id; empty for the default */
  uint32_t visual_answers;   /* KrAgentVisualAnswers */
  uint32_t permission_level; /* KrAgentPermissionLevel */
  KrTabId chat_tab; /* the new tab page that the chat fills, or 0 */
  /* Appended: the width that the user gave the chat beside a page, in DIPs, or
   * 0 for the interface's own. */
  uint32_t chat_width;
  /* Appended: what the user's search engine suggests for the text of a chat
   * field, and that text. See SUGGEST_SEARCHES. */
  KrStr search_text;
  const KrStr* searches;
  size_t search_count;
} KrAgentState;

typedef enum KrAgentProviderTier {
  KR_AGENT_TIER_BROWSER_ONLY = 0,
  KR_AGENT_TIER_RESTRICTED = 1
} KrAgentProviderTier;
enum KrAgentProviderFlags {
  KR_AGENT_PROVIDER_INSTALLED = 1u << 0,
  KR_AGENT_PROVIDER_SIGNED_IN = 1u << 1,
  KR_AGENT_PROVIDER_CAN_SIGN_IN = 1u << 2,
  KR_AGENT_PROVIDER_SANDBOXED = 1u << 3,
  KR_AGENT_PROVIDER_WEB_ACCESS = 1u << 4, /* provider-side web access */
  KR_AGENT_PROVIDER_CONSENTED = 1u << 5,  /* one-time consent recorded */
  KR_AGENT_PROVIDER_DEFAULT = 1u << 6
};
/* How far connecting a provider is. The records and the question that waits
 * for it stay as they are, whatever comes of it. */
typedef enum KrAgentSetup {
  KR_AGENT_SETUP_NONE = 0,
  KR_AGENT_SETUP_DOWNLOADING = 1, /* setup_progress */
  KR_AGENT_SETUP_UNPACKING = 2,
  KR_AGENT_SETUP_SIGNING_IN = 3, /* the user signs in, in a tab */
  KR_AGENT_SETUP_FAILED = 4      /* setup_error */
} KrAgentSetup;
typedef enum KrAgentSetupError {
  KR_AGENT_SETUP_ERROR_OTHER = 0,
  KR_AGENT_SETUP_ERROR_OFFLINE = 1,
  KR_AGENT_SETUP_ERROR_NO_SPACE = 2,
  KR_AGENT_SETUP_ERROR_NOT_VERIFIED = 3, /* not what the provider published */
  KR_AGENT_SETUP_ERROR_TIMED_OUT = 4,
  KR_AGENT_SETUP_ERROR_NOT_ELIGIBLE = 5 /* the account can't be used here */
} KrAgentSetupError;
/* One level of a model's reasoning control (T3's reasoning option). */
typedef struct KrAgentChoice {
  size_t struct_size;
  KrStr id;
  KrStr name;
  bool is_default;
} KrAgentChoice;
typedef struct KrAgentModel {
  size_t struct_size;
  KrStr id;
  KrStr name;
  bool is_default;
  /* Appended: the model's reasoning levels, if it has a reasoning control.
   * Elements are reasoning_size bytes apart. */
  const KrAgentChoice* reasoning;
  size_t reasoning_count;
  size_t reasoning_size;
  /* Appended: the user keeps it among the favourites. */
  bool is_favorite;
} KrAgentModel;
/* One T3 provider instance. A restricted instance, or one with provider-side
 * web access, needs SET_CONSENT before its first START. */
typedef struct KrAgentProvider {
  size_t struct_size;
  KrAgentProviderId id;
  uint32_t tier;  /* KrAgentProviderTier */
  uint32_t flags; /* KrAgentProviderFlags */
  uint32_t order;
  KrStr name;
  KrStr detail; /* the tier's reason and its remaining local capabilities */
  KrStr status; /* sign-in or availability text; empty when ready */
  const KrAgentModel* models;
  size_t model_count;
  size_t model_size;
  /* Appended: the provider's mark as T3 names it ("claude", "openai",
   * "opencode", "cursor", "acp"); empty for none. */
  KrStr icon;
  /* Appended. CONNECT first downloads download_bytes when that isn't zero. */
  uint64_t download_bytes;
  uint32_t setup;         /* KrAgentSetup */
  int32_t setup_progress; /* 0-100 while downloading, otherwise -1 */
  uint32_t setup_error;   /* KrAgentSetupError, valid while FAILED */
  uint32_t reserved;
} KrAgentProvider;

/* A question to ask next. After an answer they come from a small model, so
 * they can repeat what a page said: one that is sent carries
 * KR_AGENT_START_SUGGESTED. */
typedef enum KrAgentVisual {
  KR_AGENT_VISUAL_NONE = 0,
  KR_AGENT_VISUAL_STUDY_CARDS = 1,
  KR_AGENT_VISUAL_QUIZ = 2,
  KR_AGENT_VISUAL_TIMELINE = 3,
  KR_AGENT_VISUAL_COMPARE = 4,
  KR_AGENT_VISUAL_STEPS = 5,
  KR_AGENT_VISUAL_GALLERY = 6,
  KR_AGENT_VISUAL_CHART = 7,
  KR_AGENT_VISUAL_DRAWING = 8,
  KR_AGENT_VISUAL_DIAGRAM = 9,
  KR_AGENT_VISUAL_FACTS = 10,
  KR_AGENT_VISUAL_WEATHER = 11
} KrAgentVisual;
typedef struct KrAgentSuggestion {
  size_t struct_size;
  uint32_t visual; /* KrAgentVisual: what the answer would show */
  uint32_t reserved;
  KrStr text; /* sent word for word */
} KrAgentSuggestion;

typedef enum KrAgentRequestKind {
  KR_AGENT_REQUEST_ACTION = 0,        /* confirm an action on the page */
  KR_AGENT_REQUEST_NAVIGATION = 1,    /* open a site that is not allowed yet */
  KR_AGENT_REQUEST_HANDOFF = 2,       /* the agent hands control to the user */
  KR_AGENT_REQUEST_FIRST_CONTEXT = 3, /* preview what the first turn shares */
  KR_AGENT_REQUEST_SIGN_IN = 4,       /* read a site with the user signed in */
  /* A program on this computer asks to use the browser. `target` is its full
   * path and `preview` the short code that it shows too. */
  KR_AGENT_REQUEST_CONNECT = 5
} KrAgentRequestKind;
enum KrAgentRequestFlags {
  KR_AGENT_REQUEST_USER_CONTENT = 1u << 0, /* the site has user content */
  KR_AGENT_REQUEST_CAN_ALWAYS_ALLOW = 1u << 1,
  KR_AGENT_REQUEST_HIGHLIGHTED = 1u << 2, /* the target is marked on the page */
  KR_AGENT_REQUEST_CAN_ALLOW_IN_CHAT = 1u << 3
};
typedef enum KrAgentDecision {
  KR_AGENT_DENY = 0,              /* also "Stop" for a handoff */
  KR_AGENT_ALLOW_ONCE = 1,        /* also "Continue" for a handoff */
  /* Adds the site to the list of allowed ones. For a CONNECT request: the
   * program may use the browser from now on. */
  KR_AGENT_ALWAYS_ALLOW_SITE = 2,
  KR_AGENT_ALLOW_SITE_IN_CHAT =
      3 /* sign-in grant for this site and chat only */
} KrAgentDecision;
/* Pending until the host removes it; the module reports one decision. */
typedef struct KrAgentRequest {
  size_t struct_size;
  KrAgentRecordId id;
  uint32_t kind;  /* KrAgentRequestKind */
  uint32_t flags; /* KrAgentRequestFlags */
  KrStr title;
  KrStr detail;
  KrStr target;  /* URL or origin, when the request has one */
  KrStr preview; /* FIRST_CONTEXT: the filtered context to be shared */
  /* Appended. The program that asks, by its KrAgentConnection or, before it
   * has one, by the ID that it gets. Zero for the shown chat. */
  KrAgentRecordId connection;
} KrAgentRequest;

typedef enum KrAgentActivityState {
  KR_AGENT_ACTIVITY_RUNNING = 0,
  KR_AGENT_ACTIVITY_DONE = 1,
  KR_AGENT_ACTIVITY_FAILED = 2,
  KR_AGENT_ACTIVITY_DENIED = 3
} KrAgentActivityState;
/* What the browser ran for the shown session. A new id appends. */
typedef struct KrAgentActivity {
  size_t struct_size;
  KrAgentRecordId id;
  uint32_t state; /* KrAgentActivityState */
  KrStr tool;
  KrStr description;
} KrAgentActivity;

enum KrAgentSessionFlags {
  KR_AGENT_SESSION_ARCHIVED = 1u << 0,
  KR_AGENT_SESSION_RECOVERABLE = 1u << 1, /* Resume is possible */
  KR_AGENT_SESSION_ACTIVE = 1u << 2
};
/* A saved session. `detail` is display text such as the provider and when it
 * was last used; `updated` (Unix milliseconds) orders the lists. */
typedef struct KrAgentSession {
  size_t struct_size;
  KrAgentRecordId id;
  uint32_t flags; /* KrAgentSessionFlags */
  KrAgentProviderId provider;
  int64_t updated;
  KrStr title;
  KrStr detail;
} KrAgentSession;

typedef enum KrAgentSkillOrigin {
  KR_AGENT_SKILL_BUILT_IN = 0,
  KR_AGENT_SKILL_USER = 1,
  KR_AGENT_SKILL_IMPORTED = 2
} KrAgentSkillOrigin;
enum KrAgentSkillFlags {
  KR_AGENT_SKILL_EDITED = 1u << 0,       /* a user copy of a built-in */
  KR_AGENT_SKILL_NEEDS_REVIEW = 1u << 1, /* imported or changed since review */
  KR_AGENT_SKILL_PLUGIN = 1u << 2        /* instructions from a plugin */
};
typedef struct KrAgentSkill {
  size_t struct_size;
  KrAgentRecordId id;
  uint32_t origin; /* KrAgentSkillOrigin */
  uint32_t flags;  /* KrAgentSkillFlags */
  KrStr name;
  KrStr description;
  KrStr instructions;
  KrStr ignored; /* review text: components that were not imported */
  const KrAgentProviderId* enabled; /* instances that use this skill */
  size_t enabled_count;
} KrAgentSkill;

enum KrAgentSiteFlags {
  KR_AGENT_SITE_VALID = 1u << 0, /* agent_site_flags only */
  KR_AGENT_SITE_USER_CONTENT = 1u << 1
};
/* A site the agent can open without asking. */
typedef struct KrAgentSite {
  size_t struct_size;
  KrAgentRecordId id;
  uint32_t flags; /* KrAgentSiteFlags */
  KrStr origin;
} KrAgentSite;

typedef enum KrAgentCommandKind {
  KR_AGENT_COMMAND_START = 0, /* provider, model, text = prompt, flags */
  KR_AGENT_COMMAND_SEND = 1,  /* text; model, if set, from this turn on */
  KR_AGENT_COMMAND_STOP = 2,
  KR_AGENT_COMMAND_NEW_SESSION = 3, /* closes the shown session */
  KR_AGENT_COMMAND_SIGN_IN = 4,     /* provider */
  KR_AGENT_COMMAND_REFRESH_PROVIDERS = 5,
  KR_AGENT_COMMAND_SET_CONSENT = 6,     /* provider, value 1 allow, 0 revoke */
  KR_AGENT_COMMAND_OPEN_SESSION = 7,    /* id; read-only */
  KR_AGENT_COMMAND_RESUME_SESSION = 8,  /* id, provider, model, text, flags */
  KR_AGENT_COMMAND_ARCHIVE_SESSION = 9, /* id, value 1 archive, 0 unarchive */
  KR_AGENT_COMMAND_DELETE_SESSION = 10, /* id */
  KR_AGENT_COMMAND_DELETE_HISTORY = 11, /* every saved session */
  KR_AGENT_COMMAND_SET_HISTORY = 12,    /* value 1 save sessions, 0 off */
  KR_AGENT_COMMAND_SET_ARCHIVE_AFTER = 13, /* value days, 0 never */
  KR_AGENT_COMMAND_SET_DELETE_AFTER = 14,  /* value days, 0 never */
  KR_AGENT_COMMAND_UPDATE_COMPONENT = 15,
  /* id 0 creates; name, description, text = instructions, providers. */
  KR_AGENT_COMMAND_SAVE_SKILL = 16,
  KR_AGENT_COMMAND_SET_SKILL_PROVIDERS = 17, /* id, providers */
  KR_AGENT_COMMAND_RESET_SKILL = 18,         /* id of an edited built-in */
  KR_AGENT_COMMAND_REMOVE_SKILL = 19,        /* id */
  KR_AGENT_COMMAND_APPROVE_SKILL = 20,       /* id, after its review */
  KR_AGENT_COMMAND_IMPORT_SKILL = 21, /* value 0 folder, 1 .zip; host dialog */
  KR_AGENT_COMMAND_ADD_SITE = 22,     /* text; flags KrAgentSiteFlags */
  KR_AGENT_COMMAND_REMOVE_SITE = 23,  /* id */
  /* value 1: the full-page New Tab chat, with no page beside it; 0: docked
     beside the active page. Sent while visible, on open and on each change. A
     module with set_agent_suggestions sends it only when the user moves the
     chat: into a tab of its own, which chat_tab then names, or out of it. */
  KR_AGENT_COMMAND_SET_SURFACE = 24,
  KR_AGENT_COMMAND_SET_NAVIGATION_PERMISSION = 25, /* value: permission */
  KR_AGENT_COMMAND_SET_CONTEXT_TAB = 26, /* id: browser tab id, or 0 to clear */
  /* A new chat with a question from the search bar: provider, model,
     reasoning, text, flags, context_tabs. It fills the active tab where that is
     a new tab page, and stands beside the page otherwise. */
  KR_AGENT_COMMAND_ASK = 27,
  /* The user opened a chat field, and a question may follow. Nothing of it is
     known yet. */
  KR_AGENT_COMMAND_PREPARE = 28,
  /* provider: download what it needs, let the user sign in and record the
     consent. Its record shows how far that is. */
  KR_AGENT_COMMAND_CONNECT = 29,
  KR_AGENT_COMMAND_CANCEL_CONNECT = 30,     /* provider */
  KR_AGENT_COMMAND_SET_NEXT_MODEL = 31,     /* provider, model, reasoning */
  KR_AGENT_COMMAND_SET_VISUAL_ANSWERS = 32, /* value: KrAgentVisualAnswers */
  KR_AGENT_COMMAND_SET_PROMPT_SUGGESTIONS = 33,    /* value 1 on, 0 off */
  KR_AGENT_COMMAND_SET_HAND_OVER_SUGGESTIONS = 34, /* value 1 on, 0 off */
  KR_AGENT_COMMAND_SET_PROGRAM_ACCESS = 35,        /* value 1 on, 0 off */
  KR_AGENT_COMMAND_SET_PERMISSION_LEVEL = 36, /* value: KrAgentPermissionLevel */
  /* provider, model, value 1 keep, 0 forget */
  KR_AGENT_COMMAND_SET_FAVORITE_MODEL = 37,
  /* value: KrAgentState.chat_width, which the profile remembers */
  KR_AGENT_COMMAND_SET_CHAT_WIDTH = 38,
  /* text: what stands in a chat field, or nothing when it's empty or closed.
     The answer comes in KrAgentState.searches, where the user lets the search
     engine suggest. */
  KR_AGENT_COMMAND_SUGGEST_SEARCHES = 39
} KrAgentCommandKind;
enum KrAgentStartFlags {
  KR_AGENT_START_ALLOW_ACTIONS = 1u << 0,
  KR_AGENT_START_ALLOW_RESEARCH = 1u << 1,
  KR_AGENT_START_ALLOW_TAB_LIST = 1u << 2,
  KR_AGENT_START_ALLOW_ORGANIZE = 1u << 3,
  KR_AGENT_START_ALLOW_HISTORY = 1u << 4,
  /* ASK, SEND: the text is a KrAgentSuggestion, not the user's own words. */
  KR_AGENT_START_SUGGESTED = 1u << 5,
  /* ASK: the bar was opened for a new tab, which the chat fills. */
  KR_AGENT_START_IN_NEW_TAB = 1u << 6
};
/* Only from explicit user input. ADD_SITE sets KR_AGENT_SITE_USER_CONTENT
 * after the module showed the user-content warning. */
typedef struct KrAgentCommand {
  size_t struct_size;
  uint32_t kind;  /* KrAgentCommandKind */
  uint32_t flags; /* KrAgentStartFlags or KrAgentSiteFlags */
  KrAgentRecordId id;
  KrAgentProviderId provider;
  uint64_t value;
  KrStr text;
  KrStr model;
  KrStr name;
  KrStr description;
  const KrAgentProviderId* providers;
  size_t provider_count;
  /* Appended. START, SEND, RESUME_SESSION: a KrAgentChoice id of the model's
   * reasoning control; empty uses the model's default (SEND keeps the
   * session's). */
  KrStr reasoning;
  /* Appended. ASK, START, SEND and RESUME_SESSION: the tabs that come along.
   * Without any, START, SEND and RESUME_SESSION take KrAgentState.context_tab. */
  const KrTabId* context_tabs;
  size_t context_tab_count;
} KrAgentCommand;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_AGENT_H_ */
