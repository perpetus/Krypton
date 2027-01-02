#ifndef KRYPTON_UI_ABI_HOST_H_
#define KRYPTON_UI_ABI_HOST_H_

#include "krypton_ui/abi/core/types.h"
#include "krypton_ui/abi/library.h"
#include "krypton_ui/abi/settings.h"

#ifdef __cplusplus
extern "C" {
#endif

struct KrAddressState;
struct KrAgentCommand;
struct KrAgentLook;
struct KrAgentProgramAction;
struct KrAppearancePrefs;
struct KrBoost;
struct KrDialogAction;
struct KrDialogStyle;
struct KrFolderCommand;
struct KrGlassBackdropRequest;
struct KrLayoutPrefs;
struct KrMultiPageCommand;
struct KrOnboardingResult;
struct KrProblemReport;
struct KrRoutingRule;
struct KrSettingsEdit;
struct KrShellMetrics;
struct KrSpace;
struct KrSyncAction;
struct KrWindowBackdrop;
struct KrWorkspaceTheme;

struct KrContainerEdit;

typedef struct KrBrowser {
  size_t struct_size;
  void* self;

  void (*activate_tab)(void* self, KrTabId tab);
  void (*close_tab)(void* self, KrTabId tab);
  void (*new_tab)(void* self);
  void (*move_tab)(void* self, KrTabId tab, KrSpaceId space, size_t to_index);
  void (*set_tab_flags)(void* self,
                        KrTabId tab,
                        uint32_t mask,
                        uint32_t values);
  void (*switch_space)(void* self, KrSpaceId space);

  void (*navigate)(void* self, KrStr text, uint32_t disposition);
  void (*nav_command)(void* self, uint32_t command);
  void (*query_suggestions)(void* self, uint32_t request_id, KrStr text);
  void (*accept_suggestion)(void* self,
                            uint32_t request_id,
                            size_t index,
                            uint32_t disposition);

  void (*invoke_action)(void* self, KrActionId action, KrRect anchor);
  void (*request_menu)(void* self,
                       uint32_t request_id,
                       uint32_t kind,
                       uint64_t target,
                       KrRect anchor);
  void (*menu_command)(void* self, uint32_t request_id, int32_t command_id);
  void (*menu_closed)(void* self, uint32_t request_id);

  void (*window_command)(void* self, uint32_t command);
  void (*set_content_bounds)(void* self, KrRect bounds, float corner_radius);
  void (*set_anchor)(void* self,
                     uint32_t kind,
                     uint64_t id,
                     KrRect bounds,
                     bool visible);
  /* Retained for platform compatibility. Windows owns hit testing internally
   * and no longer calls this slot. */
  void (*set_drag_regions)(void* self, const KrRect* regions, size_t count);
  void (*set_layout_prefs)(void* self, const struct KrLayoutPrefs* prefs);
  void (*focus_page)(void* self);
  void (*log)(void* self, uint32_t level, KrStr message);
  /* Optional: paint the host-owned chrome backdrop in client coordinates,
   * from the top-left color to the bottom-right color. */
  void (*set_window_background)(void* self, KrColor start, KrColor end);
  /* Optional, demand-driven hover data. Reply through set_tab_preview using
   * this request id. Cancellation ends observation/capture for that request. */
  void (*request_tab_preview)(void* self, uint32_t request_id, KrTabId tab);
  void (*cancel_tab_preview)(void* self, uint32_t request_id);
  /* Preview while editing; commit=true on dismissal. Copy during the call.
   * Push confirmations/corrections back through set_workspace_theme. */
  void (*set_workspace_theme)(void* self,
                              const struct KrWorkspaceTheme* theme,
                              bool commit);
  /* Optional full backdrop, following the reference's layered gradients.
   * Older hosts retain the existing two-color set_window_background fallback.
   */
  void (*set_window_theme)(void* self,
                           const struct KrWorkspaceTheme* theme,
                           bool dark);
  /* Optional user intent. Copy the snapshot, save it and push confirmation
   * through KrShellUI.set_appearance_prefs and the existing set_theme. */
  void (*set_appearance_prefs)(void* self,
                               const struct KrAppearancePrefs* prefs);
  /* Optional synchronous shortcut fallback while the module owns focus.
   * Windows: native_message points to a const MSG, borrowed for this call.
   * Linux with KR_CREATE_LINUX_WINDOW: native_message points to a const
   * KrLinuxKeyPress. Offer an unconsumed chrome key press here once. The
   * host matches its shortcuts only and suppresses its native duplicate.
   * Return true only when consumed. Do not call pre_translate_message again;
   * defer browser mutations to the next task to avoid observer reentrancy. */
  bool (*unhandled_key)(void* self, const void* native_message);
  /* Address session notifications include open, text, focus and dismissal.
   * A request is cancelled before it is superseded or its editor closes. */
  void (*address_state_changed)(void* self, const struct KrAddressState* state);
  void (*cancel_suggestions)(void* self, uint32_t request_id);
  void (*accept_suggestion_snapshot)(void* self,
                                     uint32_t request_id,
                                     uint64_t generation,
                                     size_t index,
                                     uint32_t disposition);
  /* Copy the edit, persist off-thread and confirm through set_spaces. */
  void (*edit_workspace)(void* self,
                         uint32_t kind,
                         const struct KrSpace* space);
  void (*set_shell_metrics)(void* self, const struct KrShellMetrics* metrics);
  void (*set_window_backdrop)(void* self,
                              const struct KrWindowBackdrop* backdrop);
  /* Optional browser-tool services. Publish incremental task/permission data
   * through KrShellUI. Stop metric collection when visibility becomes false.
   * Successful edits are confirmed by upsert/remove calls, not UI guesses. */
  void (*task_manager_visibility_changed)(void* self, bool visible);
  void (*activate_task)(void* self, KrTaskId task);
  KrResult (*end_tasks)(void* self, const KrTaskId* tasks, size_t count);
  void (*site_permissions_visibility_changed)(void* self,
                                              KrStr origin,
                                              bool visible);
  KrResult (*set_site_permission)(void* self,
                                  KrPermissionId id,
                                  uint32_t setting);
  KrResult (*reset_site_permissions)(void* self, KrStr origin);
  /* Exactly one response for a user decision/dismissal. Host cancellation via
   * dismiss_permission_prompt produces no response; stale ids are ignored. */
  void (*permission_prompt_response)(void* self,
                                     uint64_t request_id,
                                     uint32_t decision);
  /* Optional: user keyboard selection in the displayed suggestion snapshot.
   * May refer to a retained older generation. This never accepts/navigates. */
  void (*select_suggestion_snapshot)(void* self,
                                     uint32_t request_id,
                                     uint64_t generation,
                                     size_t index);
  /* Optional privacy catalog. Publish on demand and confirm edits by upsert.
   * Hiding the surface ends observation; future onboarding reuses this API. */
  void (*privacy_features_visibility_changed)(void* self, bool visible);
  KrResult (*set_privacy_feature)(void* self,
                                  KrPrivacyFeatureId id,
                                  bool enabled);
  void (*relaunch_browser)(void* self);
  /* Optional downloads, media and library intents. Results arrive through
   * the matching KrShellUI upserts. Context menus use request_menu with
   * KR_MENU_DOWNLOAD and KR_MENU_LIBRARY_ITEM. */
  void (*download_command)(void* self, KrDownloadId id, uint32_t command);
  void (*media_command)(void* self, KrMediaId id, uint32_t command);
  void (*media_seek)(void* self, KrMediaId id, double seconds);
  /* Publish a section's items, and observe changes, only while it is visible.
   * Hiding it ends observation; the module keeps the last items. */
  void (*library_visibility_changed)(void* self,
                                     uint32_t section,
                                     bool visible);
  void (*library_command)(void* self,
                          uint32_t section,
                          KrLibraryItemId item,
                          uint32_t command);
  /* Optional native onboarding. Observe import sources while visible. Shared
   * search/default-browser observation ends when both native surfaces hide. */
  void (*onboarding_visibility_changed)(void* self, bool visible);
  /* Progress arrives through set_import_progress; one import at a time. */
  KrResult (*start_import)(void* self, KrImportSourceId source, uint32_t items);
  /* Opens the Windows default-apps flow. Push the resulting state when the
   * window is reactivated; never poll. */
  KrResult (*request_default_browser)(void* self);
  /* From Settings, onboarding or the address field's engine menu. The host
   * lists the suggestions for typed text again. */
  KrResult (*set_default_search_engine)(void* self, KrSearchEngineId engine);
  /* Sent exactly once for each shown onboarding. The host records completion
   * and decides whether CLOSED counts as seen. */
  void (*onboarding_finished)(void* self,
                              const struct KrOnboardingResult* result);
  /* Observe only while settings is visible. false precedes a section switch.
   * Publish capabilities/values before enabling newly supported controls. */
  void (*settings_visibility_changed)(void* self,
                                      uint32_t section,
                                      bool visible);
  KrResult (*edit_setting)(void* self, const struct KrSettingsEdit* edit);
  /* Semantic browser destinations/actions, executed in the owning profile.
   * Successful edits publish an authoritative snapshot BEFORE completion.
   * Every accepted request completes via settings_operation_result. */
  KrResult (*invoke_settings_action)(void* self,
                                     uint64_t request_id,
                                     uint32_t action);
  bool (*handle_address_key)(void* self, uint32_t key, uint32_t modifiers);
  /* Optional. Query only at setup/capability changes, never on idle ticks. */
  uint32_t (*multi_page_capabilities)(void* self);
  KrResult (*multi_page_command)(void* self,
                                 const struct KrMultiPageCommand* command);
  void(KR_UI_CALL* request_glass_backdrop)(
      void* self,
      const struct KrGlassBackdropRequest* request);
  /* Optional. Successful commands publish authoritative folder/tab updates. */
  KrResult(KR_UI_CALL* folder_command)(void* self,
                                       const struct KrFolderCommand* command);
  /* Optional persisted icon override. Empty value restores the site icon. */
  void (*set_tab_icon)(void* self, KrTabId tab, KrStr glyph);
  KrResult (*edit_boost)(void* self,
                         uint32_t kind,
                         const struct KrBoost* value);
  /* Optional event-driven, asynchronous file-removal refresh. */
  void (*refresh_downloads)(void* self);
  KrResult (*save_routing_rule)(void* self, const struct KrRoutingRule* value);
  /* Optional, one-shot switcher snapshots. At most six tabs per request.
   * Reply via set_tab_preview with this request and each matching tab. Cached
   * background snapshots must not wake tabs. Cancel releases all request data.
   */
  void (*request_tab_switcher_previews)(void* self,
                                        uint32_t request_id,
                                        const KrTabId* tabs,
                                        size_t count);
  void (*cancel_tab_switcher_previews)(void* self, uint32_t request_id);
  /* Optional. Moves an empty Space to another persistent profile; refused
   * while it holds tabs or folders. A non-empty `new_profile` creates a
   * profile with that name first and ignores `profile`. Nothing is copied
   * between profiles. */
  KrResult (*set_space_profile)(void* self,
                                KrSpaceId space,
                                KrProfileId profile,
                                KrStr new_profile);
  /* Optional. Creates a Space that uses `profile` (or a new profile, as above)
   * and switches to it. `space->id` must be zero. */
  KrResult (*create_space)(void* self,
                           const struct KrSpace* space,
                           KrProfileId profile,
                           KrStr new_profile);
  /* Optional. Start requires an explicit mic press and an address edit.
   * Stop is idempotent. Late updates for a different request are ignored. */
  void (*start_dictation)(void* self, uint32_t request_id);
  void (*stop_dictation)(void* self, uint32_t request_id);
  /* Optional. Only call from an explicit Settings control activation. */
  KrResult (*manage_local_model)(void* self,
                                 uint32_t kind,
                                 uint32_t id,
                                 uint32_t command);
  /* Returns false if the window cannot open its Agent chat. */
  bool (*open_agent_chat)(void* self);
  /* Optional Agent panel. A UI table with set_agent_suggestions gets the state,
   * the providers and the saved chats at all times, for the search bar and the
   * settings. Publish the other records only while the panel is visible;
   * false also detaches the transcript. */
  void (*agent_panel_visibility_changed)(void* self, bool visible);
  /* Reserved transcript bounds in browser-client DIPs, beside the native
   * controls. An empty rectangle detaches the transcript. */
  void (*set_agent_chat_bounds)(void* self, KrRect bounds);
  KrResult (*agent_command)(void* self, const struct KrAgentCommand* command);
  /* One KrAgentDecision for a published request. */
  KrResult (*agent_request_response)(void* self,
                                     KrAgentRecordId request,
                                     uint32_t decision);
  /* KrAgentSiteFlags for a site the user typed; synchronous and cheap. */
  uint32_t (*agent_site_flags)(void* self, KrStr site);
  /* Optional. The Agent panel's outer rectangle in browser-client DIPs and
   * its corner radius. The module draws the panel's one backdrop behind the
   * browser's content; the browser leaves this rounded area of its frame
   * unpainted and transparent so that backdrop shows through its transcript
   * and page area. An empty rectangle restores the frame. */
  void (*set_agent_surface)(void* self, KrRect bounds, float corner_radius);
  void (*sleep_tab)(void* self, KrTabId tab);
  /* Request the current catalog through set_shortcuts. */
  void (*request_shortcuts)(void* self);
  /* replace_conflict is zero on first attempt. Otherwise replace only the
   * specified command's binding, atomically, if it still conflicts. */
  KrShortcutEditResult (*set_shortcut)(void* self,
                                       uint32_t command,
                                       KrShortcutChord chord,
                                       uint32_t replace_conflict);
  KrShortcutEditResult (*unassign_shortcut)(void* self, uint32_t command);
  /* Zero resets all. Set/unassign/reset publish set_shortcuts on success;
   * other binding changes also publish while the section is visible. */
  KrShortcutEditResult (*reset_shortcut)(void* self, uint32_t command);
  /* Idempotent and scoped to this UI attachment. The host must also clear
   * suspension when the attachment is destroyed. */
  void (*suspend_shortcuts)(void* self, bool suspended);
  /* Optional. An empty title clears the custom name. On success the host
   * publishes the effective title through tab_updated. */
  KrResult (*rename_tab)(void* self, KrTabId tab, KrStr title);
  /* Optional. Asks the host to open the rename editor; the host answers with
   * show_tab_rename_editor carrying the current custom title. */
  void (*request_tab_rename)(void* self, KrTabId tab);
  /* Optional. Returns a pinned tab to its pinned page; the host clears
   * KR_TAB_AWAY_FROM_PIN through tab_updated. */
  void (*reset_pinned_tab)(void* self, KrTabId tab);
  /* Optional. Moves the quick window's tab, with its history, into the current
   * Space's main window, then closes the quick window. */
  void (*promote_quick_window)(void* self);
  /* Reserved legacy download drag slot. The module no longer uses it. */
  void (*begin_download_drag)(void* self, KrDownloadId id);
  /* Optional. Zero dismisses the intro for the profile. A nonzero download
   * hides only that card in this quick window, leaving the download intact. */
  void (*dismiss_quick_window_notice)(void* self, KrDownloadId download);
  /* Optional. Answers the current Glance prompt. Dismissal counts as keep. */
  void (*answer_glance_prompt)(void* self, bool keep);
  /* Optional replacement for set_content_bounds. Same client DIP bounds and
   * delivery semantics. Each radius applies to both corners on that edge.
   * Zero makes that edge square. */
  void (*set_content_bounds_with_radii)(void* self,
                                        KrRect bounds,
                                        float top_radius,
                                        float bottom_radius);
  /* Optional. Move an extension to its zero-based final index among the
   * extensions in the indicated area. pinned=true selects the pinned area;
   * false selects unpinned extensions in More tools. Reject a stale id or
   * membership mismatch. Publish the authoritative new order through
   * set_actions and republish the affected open More tools menu, if any. */
  void (*move_extension_action)(void* self,
                                KrActionId action,
                                bool pinned,
                                size_t to_index);
  /* Optional. Delete a deletable suggestion from the current published
   * snapshot. Uses the same request, generation and index as
   * accept_suggestion_snapshot. Ignore stale identities. Keep the editor
   * and its text open, then publish the updated results and selection. */
  void (*delete_suggestion_snapshot)(void* self,
                                     uint32_t request_id,
                                     uint64_t generation,
                                     size_t index);
  /* Request the current editable catalog. Reply via set_containers. */
  KrResult (*request_containers)(void* self, KrProfileId profile);
  /* Apply an editable-catalog change. The host allocates ids and publishes
   * authoritative deltas on success. */
  KrResult (*edit_container)(void* self, const struct KrContainerEdit* edit);
  /* Open a blank foreground tab in the specified Space and container. The
   * captured profile must still own the Space and contain the editable id. An
   * empty id opens it without a container, even if the Space has a default. */
  KrResult (*new_tab_in_container)(void* self,
                                   KrSpaceId space,
                                   KrProfileId profile,
                                   KrStr id);
  /* Get the Space default via the UI table's set_space_default_container.
   * The reply carries the current resolved profile. */
  KrResult (*request_space_default_container)(void* self, KrSpaceId space);
  /* Persist the Space default. Empty id clears it. Reject a mismatched
   * profile or an id outside that profile's editable catalog. Publish the
   * confirmed value via the UI table's set_space_default_container. */
  KrResult (*set_space_default_container)(void* self,
                                          KrSpaceId space,
                                          KrProfileId profile,
                                          KrStr id);
  KrResult (*set_library_history_query)(
      void* self, const struct KrLibraryHistoryQuery* query);
  KrResult (*load_more_library_history)(void* self, uint64_t generation);
  KrResult (*set_library_item_enabled)(void* self, uint32_t section,
                                       KrLibraryItemId item, bool enabled);
  KrResult (*move_space)(void* self, KrSpaceId space, size_t to_index);
  KrResult (*move_space_tab)(void* self, KrTabId tab, KrSpaceId space,
                              size_t to_index);
  /* Optional. Begin a window-owned, transient Space (seed.id must be zero).
   * Publish its catalog entry, profile and selection before replying via
   * space_draft_ready with the same nonzero request. Copy the borrowed seed
   * before returning. Discard any unfinished draft when its window closes. */
  KrResult (*begin_space_draft)(void* self, uint64_t request,
                               const struct KrSpace* seed);
  /* Optional. Apply workspace, theme and container edits to the draft until
   * commit makes it durable. Commit validates the final staged edits and
   * returns an error without dropping the draft if they cannot be applied.
   * Discard removes just this draft and restores the previous selection only
   * if the draft is still selected. */
  KrResult (*finish_space_draft)(void* self, KrSpaceId space, bool commit);
  /* Optional inbox previews. Reply via set_inbox_preview with the same nonzero
   * request: at once with what is known, then again whenever it changes until
   * the request is cancelled or replaced. */
  KrResult (*request_inbox_preview)(void* self, uint32_t request_id,
                                    KrTabId tab);
  void (*cancel_inbox_preview)(void* self, uint32_t request_id);
  /* OPEN and COMPOSE select the tab, in its Space, and load the page there. */
  KrResult (*run_inbox_command)(void* self, KrTabId tab,
                                uint32_t command /* KrInboxCommand */,
                                KrStr argument);
  /* Optional. Store the look for the profile, then publish it to each of its
   * windows through the UI table's set_interface_theme. Copy the record before
   * returning. Reject themes that aren't UTF-8 or are larger than
   * KR_INTERFACE_THEMES_MAX_BYTES, and keep what was stored. */
  KrResult (*set_interface_theme)(void* self,
                                  const struct KrInterfaceTheme* theme);
  /* Required for KR_LINUX_WINDOW_WAYLAND. The module calls this after queuing
   * subsurface placement. Schedule a coalesced parent commit for this
   * generation through the host's normal frame path, even if the page has no
   * damage. Do not commit or call the module reentrantly from this callback. */
  void (*request_linux_parent_commit)(void* self, uint64_t generation);
  /* Required for KR_LINUX_WINDOW_WAYLAND. The module publishes effective
   * keyboard ownership for the presented shell and parent generation.
   * Apply before returning, without reentering the module or changing native
   * focus. While CHROME is set, suppress the host's native key path, including
   * shortcuts, and keep page text input disabled. On receipt of zero, restore
   * the page only if this shell and generation still own the handoff.
   * Deliver releases only for presses delivered to that same owner.
   * Release page IME before the module enables its text input. When returning
   * ownership, the module disables its text input first. */
  void (*linux_keyboard_changed)(void* self,
                                 uint64_t generation,
                                 uint32_t flags /* KrLinuxKeyboardFlags */);
  /* Optional. The module's own code failed. Called where it failed, before the
   * module cleans up, so a dump taken now shows the cause. Copy the record and
   * return; with KR_PROBLEM_FATAL, save it first. Don't call the module, run a
   * message loop or close the window from this callback. */
  void (*report_problem)(void* self, const struct KrProblemReport* report);
  /* Optional. The module refused a tab change, so its list no longer matches
   * the window's. Reply after this callback returns, through the UI table's
   * set_tabs. */
  void (*request_tabs)(void* self);
  /* Required for show_dialog. The user acted on a dialog. Copy the record,
   * and act after this callback returns: ignore a dialog that has closed since.
   * The dialog stays on screen until the UI table's dismiss_dialog. */
  void (*dialog_action)(void* self, const struct KrDialogAction* action);
  /* Optional. Called when the window's shell is created and whenever the look,
   * theme or accent changes it. Copy the record before returning. */
  void (*set_dialog_style)(void* self, const struct KrDialogStyle* style);
  /* Required for show_find_bar. The user acted on the bar. Copy the record,
   * and act after this callback returns. */
  void (*find_action)(void* self, const struct KrFindAction* action);
  /* Optional. The user pressed the chrome while an extension's popup is open,
   * which KR_ACTION_ACTIVE on the extension's action says. The press leaves
   * the popup's window active. Close the popup after this callback returns. */
  void (*dismiss_extension_popup)(void* self);
  /* Optional. A tab is dragged over the page. MOVE returns whether the tab can
   * join the page as a split. The host then draws the tab at the pointer, and
   * its place while the pointer is near a side of the pages, until a DROP or
   * CANCEL. The module draws neither. DROP returns whether the tab joins. */
  bool (*drag_tab_over_page)(void* self, const struct KrTabPageDrag* drag);
  /* Optional. The Media section shows other items, or a preview opened, moved
   * or closed. Copy the record before returning. A module whose UI table lacks
   * set_library_media_preview gets pictures of the newest items instead. */
  void (*set_library_media_view)(void* self,
                                 const struct KrLibraryMediaView* view);
  /* Optional. Names the container of the tab that the next navigate or
   * accept_suggestion_snapshot call opens, and holds for that one call. The
   * rules of new_tab_in_container apply: an empty id opens the tab without a
   * container, even if the Space has a default. On an error, don't make the
   * call that this was for. */
  KrResult (*set_next_tab_container)(void* self,
                                     KrSpaceId space,
                                     KrProfileId profile,
                                     KrStr id);
  /* Optional. The sync settings came on screen, or went away. While they are
   * on screen, the host publishes through the UI table's set_sync_state: once
   * after this callback returns, and again on every change. */
  void (*observe_sync)(void* self, bool visible);
  /* Required with observe_sync. Copy the action before returning, and act after
   * that. The outcome arrives as a new state. */
  KrResult (*sync_action)(void* self, const struct KrSyncAction* action);
  /* Optional. Copy the action before returning, and act after that. What came
   * of it arrives through the UI table's set_agent_hand_over and
   * upsert_agent_connection. */
  KrResult (*agent_program_action)(void* self,
                                   const struct KrAgentProgramAction* action);
  /* Optional. The chat's colors, before its first set_agent_surface and on each
   * change. The module that calls this draws no backdrop behind the chat, so
   * the host fills the agent surface with the background color instead of
   * leaving it transparent. Copy the record before returning. */
  void (*set_agent_look)(void* self, const struct KrAgentLook* look);
  /* Optional. The folder with this profile's plugins, as an absolute path, or
   * empty where none may run: in private and guest windows. It may not exist
   * yet. Valid until the next call. */
  KrStr (*plugins_folder)(void* self);
  /* Required with plugins_folder. Shows the folder in the file manager. */
  void (*open_plugins_folder)(void* self);
  /* Required by the UI table's submit_plugin_draft. Copy the record before
   * returning. */
  void (*report_plugin_draft)(void* self,
                              const struct KrPluginDraftReport* report);
} KrBrowser;

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_HOST_H_ */
