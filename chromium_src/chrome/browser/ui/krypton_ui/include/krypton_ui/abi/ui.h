#ifndef KRYPTON_UI_ABI_UI_H_
#define KRYPTON_UI_ABI_UI_H_

#include "krypton_ui/abi/core/types.h"
#include "krypton_ui/abi/menus.h"
#include "krypton_ui/abi/multi_page.h"
#include "krypton_ui/abi/plugins.h"

#ifdef __cplusplus
extern "C" {
#endif

struct KrAddressEdit;
struct KrAgentActivity;
struct KrAgentConnection;
struct KrAgentHandOver;
struct KrAgentProgram;
struct KrAgentProvider;
struct KrAgentRequest;
struct KrAgentSession;
struct KrAgentSite;
struct KrAgentSkill;
struct KrAgentState;
struct KrAgentSuggestion;
struct KrAppearancePrefs;
struct KrBoost;
struct KrBrowser;
struct KrBrowserTask;
struct KrDefaultBrowserState;
struct KrDialog;
struct KrDictationUpdate;
struct KrDownload;
struct KrFolder;
struct KrGlassBackdropFrame;
struct KrGlassBackdropResource;
struct KrImportProgress;
struct KrImportSource;
struct KrInboxPreview;
struct KrInboxTab;
struct KrLayoutPrefs;
struct KrLinuxWindow;
struct KrLibraryItem;
struct KrLibrarySectionState;
struct KrLibraryHistoryState;
struct KrLocalModelsSnapshot;
struct KrLocalModelsSnapshotV2;
struct KrMediaSession;
struct KrNativeFocus;
struct KrOnboardingRequest;
struct KrPermissionPrompt;
struct KrPrivacyFeature;
struct KrProfileChoice;
struct KrQuickWindowInfo;
struct KrRoutingRule;
struct KrSearchEngine;
struct KrSettingsOperationResult;
struct KrSettingsSnapshot;
struct KrShortcutCommand;
struct KrSitePermission;
struct KrSpace;
struct KrSpaceProfile;
struct KrSuggestion;
struct KrSyncState;
struct KrTheme;
struct KrWindowState;
struct KrWorkspaceTheme;

/* Module side. Filled by kr_ui_create, read by the host. */
struct KrContainer;
struct KrContainerCatalog;

typedef struct KrShellUI {
  size_t struct_size;
  void* self;

  void (*destroy)(void* self);

  /* Reports changed content bounds synchronously, before returning. Native
   * rendering stays coalesced on the UI queue. set_content_bounds can therefore
   * run inside this call; the host must not assume notification is deferred. */
  void (*set_window_state)(void* self, const struct KrWindowState* state);
  void (*set_theme)(void* self, const struct KrTheme* theme);
  void (*set_layout_prefs)(void* self, const struct KrLayoutPrefs* prefs);

  void (*put_image)(void* self, const struct KrImage* image);
  void (*drop_image)(void* self, KrImageId image);

  void (*set_spaces)(void* self,
                     const struct KrSpace* spaces,
                     size_t count,
                     size_t element_size,
                     KrSpaceId active);
  void (*tab_inserted)(void* self, size_t index, const struct KrTab* tab);
  void (*tab_updated)(void* self, const struct KrTab* tab);
  void (*tab_moved)(void* self, KrTabId tab, size_t to_index);
  void (*tab_removed)(void* self, KrTabId tab);
  void (*set_active_tab)(void* self, KrTabId tab);

  void (*set_nav_state)(void* self, const struct KrNavState* state);
  void (*set_actions)(void* self,
                      const struct KrAction* actions,
                      size_t count,
                      size_t element_size);
  void (*set_suggestions)(void* self,
                          uint32_t request_id,
                          const struct KrSuggestion* items,
                          size_t count,
                          size_t element_size);
  /* Repeating a show call for an open request updates its rows in place. */
  void (*show_menu)(void* self,
                    uint32_t request_id,
                    const struct KrMenu* menus,
                    size_t menu_count,
                    size_t element_size);

  /* Ctrl+L / Ctrl+T: open the address field. */
  void (*focus_address)(void* self, bool select_all);

  /* Retained for compatibility. Windows preprocesses removed messages through
   * its per-thread hook; this slot returns false there to prevent duplicate
   * preprocessing by older host pumps. */
  bool (*pre_translate_message)(void* self, const void* native_message);

  /* Optional localization/customization. Copies both UTF-8 strings. An empty
   * text restores the default. Unknown keys return KR_ERR_INVALID_ARGUMENT.
   * Keys are documented in docs/ui-customization.md. */
  KrResult (*set_ui_text)(void* self, KrStr key, KrStr text);
  /* Optional. Native controls inherit this writing direction. Sidebar side
   * remains a separate layout preference. */
  void (*set_text_direction)(void* self, bool right_to_left);
  /* Optional: forward a host-owned surface's context request, in client DIPs.
   * The module asks the browser for the menu through request_menu as usual. */
  void (*request_context_menu)(void* self,
                               uint32_t kind,
                               uint64_t target,
                               KrRect anchor);
  /* Optional, same request/ownership rules as show_menu. */
  void (*show_menu_with_glyphs)(void* self,
                                uint32_t request_id,
                                const KrMenuWithGlyphs* menus,
                                size_t menu_count,
                                size_t element_size);
  /* Optional. Stale replies are ignored. Fields are copied during the call. */
  KrResult (*set_tab_preview)(void* self,
                              uint32_t request_id,
                              const struct KrTabPreview* preview);
  KrResult (*set_workspace_theme)(void* self,
                                  const struct KrWorkspaceTheme* theme);
  KrResult (*show_theme_editor)(void* self, KrSpaceId space);
  /* Optional rich panel. HEADER and CONTROLS rows refer to child menus.
   * Existing show_menu slots keep their native context-menu presentation. */
  void (*show_menu_panel)(void* self,
                          uint32_t request_id,
                          const KrMenuWithGlyphs* menus,
                          size_t menu_count,
                          size_t element_size);
  KrResult (*set_load_progress)(void* self,
                                const struct KrLoadProgress* progress);
  KrResult (*set_appearance_prefs)(void* self,
                                   const struct KrAppearancePrefs* prefs);
  KrResult (*show_settings)(void* self, uint32_t section);
  /* Opens/replaces editor text and starts a fresh query, including empty text.
   * These calls never navigate. Dismissal notifies the host once. */
  KrResult (*set_address_text)(void* self, KrStr text, bool select_all);
  void (*dismiss_address)(void* self);
  /* Generation is nonzero and increases within one request. Old/stale replies
   * are ignored. Use only with accept_suggestion_snapshot on the host table. */
  KrResult (*set_suggestion_snapshot)(void* self,
                                      uint32_t request_id,
                                      uint64_t generation,
                                      const struct KrSuggestion* items,
                                      size_t count,
                                      size_t element_size);
  /* Cancels pending or visible presentation; menu_closed fires once. */
  void (*dismiss_menu)(void* self, uint32_t request_id);
  /* Zero creates a workspace; an existing id edits it. Delete is unavailable
   * for the first (default) workspace. Requires edit_workspace. */
  KrResult (*show_workspace_editor)(void* self, KrSpaceId space);
  /* Optional tiled panel capability. Same ownership as show_menu_panel;
   * additionally accepts GRID, SECTION and FOOTER rows and tile badges.
   * Check this slot before sending those rows to an older UI. */
  void (*show_menu_panel_with_tiles)(void* self,
                                     uint32_t request_id,
                                     const struct KrMenu* menus,
                                     size_t menu_count,
                                     size_t element_size);
  /* Optional native browser-tool surfaces. All payload strings are copied.
   * Repeated opens activate the existing window. Data updates are incremental.
   */
  KrResult (*show_task_manager)(void* self);
  KrResult (*upsert_task)(void* self, const struct KrBrowserTask* task);
  KrResult (*remove_task)(void* self, KrTaskId task);
  KrResult (*show_site_permissions)(void* self,
                                    KrStr origin); /* empty: all sites */
  KrResult (*upsert_site_permission)(void* self,
                                     const struct KrSitePermission* permission);
  KrResult (*remove_site_permission)(void* self, KrPermissionId permission);
  KrResult (*show_permission_prompt)(void* self,
                                     const struct KrPermissionPrompt* prompt);
  void (*dismiss_permission_prompt)(void* self, uint64_t request_id);
  /* Model-driven edit: no new query, focus change or state notification.
   * Stale requests/revisions and updates during composition are ignored.
   * Invalid UTF-8/selection bounds return KR_ERR_INVALID_ARGUMENT.
   * Text is copied during the call. */
  KrResult (*set_address_edit)(void* self, const struct KrAddressEdit* edit);
  /* Copies the target, reveals compact chrome and focuses after its render.
   * A later focus request supersedes an earlier one. */
  KrResult (*focus_native)(void* self, const struct KrNativeFocus* target);
  KrResult (*upsert_privacy_feature)(void* self,
                                     const struct KrPrivacyFeature* feature);
  KrResult (*remove_privacy_feature)(void* self, KrPrivacyFeatureId id);
  /* Optional downloads, media sessions and library. All records are copied.
   * Unknown ids on removal return KR_ERR_INVALID_ARGUMENT. */
  KrResult (*upsert_download)(void* self, const struct KrDownload* download);
  KrResult (*remove_download)(void* self, KrDownloadId id);
  KrResult (*upsert_media_session)(void* self,
                                   const struct KrMediaSession* session);
  KrResult (*remove_media_session)(void* self, KrMediaId id);
  KrResult (*set_library_section)(void* self,
                                  const struct KrLibrarySectionState* state);
  /* before == 0 appends; otherwise a new item is inserted before that one. */
  KrResult (*upsert_library_item)(void* self,
                                  const struct KrLibraryItem* item,
                                  KrLibraryItemId before);
  KrResult (*remove_library_item)(void* self, KrLibraryItemId id);
  /* Opens the library on a section, e.g. for "Show all downloads". */
  KrResult (*show_library)(void* self, uint32_t section);
  /* Optional native onboarding over this window's chrome. Returns
   * KR_ERR_UNSUPPORTED when the host table lacks onboarding_finished. */
  KrResult (*show_onboarding)(void* self,
                              const struct KrOnboardingRequest* request);
  KrResult (*upsert_import_source)(void* self,
                                   const struct KrImportSource* source);
  KrResult (*remove_import_source)(void* self, KrImportSourceId id);
  KrResult (*set_import_progress)(void* self,
                                  const struct KrImportProgress* progress);
  KrResult (*set_default_browser_state)(
      void* self,
      const struct KrDefaultBrowserState* state);
  /* Sent while Settings, onboarding or the address field is open. */
  KrResult (*upsert_search_engine)(void* self,
                                   const struct KrSearchEngine* engine);
  KrResult (*remove_search_engine)(void* self, KrSearchEngineId id);
  KrResult (*set_settings_snapshot)(void* self,
                                    const struct KrSettingsSnapshot* snapshot);
  KrResult (*settings_operation_result)(
      void* self,
      const struct KrSettingsOperationResult* result);
  /* Optional transient native confirmation. Text is copied during the call. */
  KrResult (*show_notification)(void* self, KrStr text);
  KrResult (*set_suggestion_selection)(void* self,
                                       uint32_t request_id,
                                       uint64_t generation,
                                       size_t index);
  /* Optional append-only multi-page extension. Stateless layout/reducers are
   * usable without enabling native presentation. For output arrays, counts
   * are capacities on entry and actual counts on success. Initialize each
   * output element's struct_size. Unknown trailing bytes stay untouched.
   * Invalid inputs/capacities leave the entire output unchanged. A dissolved
   * reducer result has id=0 and member_count=0; no tabs are closed. */
  uint32_t (*multi_page_capabilities)(void* self);
  KrResult (*upsert_split_group)(void* self, const struct KrSplitGroup* group);
  KrResult (*remove_split_group)(void* self,
                                 KrSplitGroupId group,
                                 uint64_t revision);
  KrResult (*set_glance)(void* self, const struct KrGlanceState* glance);
  KrResult (*layout_split)(void* self,
                           const struct KrSplitLayoutRequest* request,
                           struct KrSplitGeometry* output);
  KrResult (*reduce_split)(void* self,
                           const struct KrSplitGroup* group,
                           const struct KrSplitEdit* edit,
                           struct KrSplitGroup* output);
  KrResult (*reduce_glance)(void* self,
                            const struct KrGlanceState* state,
                            const struct KrGlanceEdit* edit,
                            struct KrGlanceState* output);
  KrResult (*show_split_chooser)(void* self);
  KrResult (*make_split)(void* self,
                         const struct KrSplitCreateRequest* request,
                         struct KrSplitGroup* output);
  KrResult (*plan_split_copies)(void* self,
                                const struct KrSplitCopyRequest* request,
                                struct KrSplitCopyPlan* output);
  KrResult (*get_multi_page_metrics)(void* self,
                                     struct KrMultiPageMetrics* output);
  KrResult (*layout_glance)(void* self,
                            KrRect parent,
                            struct KrGlanceGeometry* output);
  /* Optional full-height card and side controls. layout_glance
   * retains its original inset/toolbar geometry for older hosts. */
  KrResult (*layout_glance_card)(void* self,
                                 KrRect parent,
                                 struct KrGlanceGeometry* output);
  /* SNAP_LAYOUTS peers only. Opens the chooser with an explicit preset. */
  KrResult (*show_split_chooser_for_layout)(void* self, KrSplitLayout layout);
  KrResult(KR_UI_CALL* register_glass_backdrop)(
      void* self,
      const struct KrGlassBackdropResource* resource);
  KrResult(KR_UI_CALL* submit_glass_backdrop)(
      void* self,
      const struct KrGlassBackdropFrame* frame);
  KrResult(KR_UI_CALL* drop_glass_backdrop)(void* self, uint64_t resource_id);
  /* Visual layout gallery for an existing split. Anchor uses client DIPs. */
  KrResult(KR_UI_CALL* show_split_options)(void* self,
                                           KrTabId tab,
                                           KrRect anchor);
  KrResult(KR_UI_CALL* upsert_folder)(void* self,
                                      const struct KrFolder* folder);
  /* Removes the subtree and clears its memberships; it never closes tabs. */
  KrResult(KR_UI_CALL* remove_folder)(void* self, KrFolderId folder);
  /* Optional shared searchable icon/emoji editor for a live tab. */
  KrResult (*show_tab_icon_editor)(void* self, KrTabId tab, KrStr glyph);
  KrResult (*show_boost_editor)(void* self, const struct KrBoost* value);
  /* Close through the shared popup/focus lifecycle before a host editor opens.
   */
  KrResult (*dismiss_library)(void* self);
  KrResult (*show_routing_editor)(void* self,
                                  const struct KrRoutingRule* value);
  /* Cancel the permission surface when its document/window is no longer valid.
   */
  void (*dismiss_site_permissions)(void* self);
  /* URL drag position in client DIPs, including drags over page content.
   * Reveals hidden chrome without taking focus; returns whether chrome accepts
   * a drop at this point. active=false ends the drag and releases its reveal.
   */
  bool (*url_drag_changed)(void* self, float x, float y, bool active);
  /* Required for KR_CREATE_HOSTED_SHELL. A window shows one profile's shell at
   * a time; a hidden shell keeps its state, drops transient UI and takes no
   * input. Ordinary shells start presented. */
  void (*set_presented)(void* self, bool presented);
  /* Optional profile choices for the Space editor, plus each Space's profile.
   * Arrays are copied during the call. */
  void (*set_space_profiles)(void* self,
                             const struct KrProfileChoice* choices,
                             size_t choice_count,
                             size_t choice_size,
                             const struct KrSpaceProfile* spaces,
                             size_t space_count,
                             size_t space_size);
  /* Optional ABI-v2 tail. Ctrl+T opens the universal launcher without creating
   * a tab; focus_address remains the current page URL editor. */
  void (*open_launcher)(void* self);
  KrResult (*set_dictation)(void* self, const struct KrDictationUpdate* update);
  KrResult (*set_local_models)(void* self,
                               const struct KrLocalModelsSnapshot* value);
  KrResult (*set_local_models_v2)(void* self,
                                  const struct KrLocalModelsSnapshotV2* value);
  /* Optional Agent panel; see the agent records above. */
  KrResult (*set_agent_state)(void* self, const struct KrAgentState* state);
  KrResult (*upsert_agent_provider)(void* self,
                                    const struct KrAgentProvider* provider);
  KrResult (*remove_agent_provider)(void* self, KrAgentProviderId id);
  KrResult (*upsert_agent_request)(void* self,
                                   const struct KrAgentRequest* request);
  KrResult (*remove_agent_request)(void* self, KrAgentRecordId id);
  KrResult (*upsert_agent_activity)(void* self,
                                    const struct KrAgentActivity* activity);
  /* Clears the activity list, e.g. for a new session. */
  KrResult (*clear_agent_activity)(void* self);
  KrResult (*upsert_agent_session)(void* self,
                                   const struct KrAgentSession* session);
  KrResult (*remove_agent_session)(void* self, KrAgentRecordId id);
  KrResult (*upsert_agent_skill)(void* self, const struct KrAgentSkill* skill);
  KrResult (*remove_agent_skill)(void* self, KrAgentRecordId id);
  KrResult (*upsert_agent_site)(void* self, const struct KrAgentSite* site);
  KrResult (*remove_agent_site)(void* self, KrAgentRecordId id);
  /* Opens or closes the panel; focus_composer moves keyboard focus to its
   * prompt box after the panel renders. */
  KrResult (*show_agent_panel)(void* self, bool visible, bool focus_composer);
  /* Places text in the native composer with a render label. Does not send. */
  KrResult (*suggest_agent_prompt)(void* self, KrStr text);
  /* Snapshot arrays and their strings are borrowed only during the call.
   * count zero clears the catalog. stride is sizeof(KrShortcutCommand). */
  KrResult (*set_shortcuts)(void* self,
                            const struct KrShortcutCommand* commands,
                            size_t count,
                            size_t stride);
  /* Optional. Opens the editor for tab, seeded with its current custom
   * title. An empty title means there is no custom name. */
  KrResult (*show_tab_rename_editor)(void* self, KrTabId tab, KrStr title);
  /* Optional. Enables the Space chooser and publishes quick-window metadata. */
  KrResult (*set_quick_window_info)(void* self,
                                    const struct KrQuickWindowInfo* info);
  /* Optional. Publish a changed top-edge color for an existing tab. Opaque
   * ARGB, or zero for unknown, including on navigation reset, interstitials
   * and errors. Publish again when a tab is added to another attachment. */
  KrResult (*set_tab_page_color)(void* self, KrTabId tab, KrColor color);

  /* Optional. Toggle the sidebar in this attachment without changing layout
   * preferences or toolbar visibility. Returns KR_ERR_UNSUPPORTED when the
   * current window or layout has no sidebar. */
  KrResult (*toggle_sidebar)(void* self);
  /* Initial, requested or recovery snapshot. Follow with keyed deltas. */
  KrResult (*set_containers)(void* self,
                             const struct KrContainerCatalog* catalog);
  KrResult (*container_inserted)(void* self,
                                  KrProfileId profile,
                                  size_t index,
                                  const struct KrContainer* container);
  KrResult (*container_updated)(void* self,
                                 KrProfileId profile,
                                 const struct KrContainer* container);
  /* Zero-based final index in the editable catalog. */
  KrResult (*container_moved)(void* self,
                              KrProfileId profile,
                              KrStr id,
                              size_t to_index);
  KrResult (*container_removed)(void* self, KrProfileId profile, KrStr id);
  /* Display metadata for a temporary or previously removed container used
   * by a live tab. Publish before binding a tab to that id. */
  KrResult (*upsert_runtime_container)(void* self,
                                        KrProfileId profile,
                                        const struct KrContainer* container);
  /* For an existing tab. Empty id clears its container binding. */
  KrResult (*set_tab_container)(void* self,
                                 KrTabId tab,
                                 KrProfileId profile,
                                 KrStr id);
  /* After Space/profile publication. Empty id means no default. */
  KrResult (*set_space_default_container)(void* self,
                                          KrSpaceId space,
                                          KrProfileId profile,
                                          KrStr id);
  KrResult (*set_library_history_state)(
      void* self, const struct KrLibraryHistoryState* state);
  KrResult (*confirm_library_command)(void* self, uint32_t section,
                                       KrLibraryItemId item, uint32_t command);
  /* Completes begin_space_draft on the initiating shell. On failure space
   * is zero. A closed shell must not receive a completion. */
  KrResult (*space_draft_ready)(void* self, uint64_t request, KrSpaceId space,
                               KrResult result);
  /* Requests inline naming after an interactive folder creation. Publish the
   * exact folder and any tab assignment first, on the initiating shell. */
  KrResult (*request_folder_rename)(void* self, KrSpaceId space,
                                    KrFolderId folder);
  /* Optional. Marks an existing tab as an inbox, or clears it. Publish again
   * when a tab is added to another attachment. */
  KrResult (*set_tab_inbox)(void* self, KrTabId tab,
                            const struct KrInboxTab* inbox);
  /* Reply to request_inbox_preview. A stale request is ignored. */
  KrResult (*set_inbox_preview)(void* self, uint32_t request_id,
                                const struct KrInboxPreview* preview);
  /* Optional. Run a KrTabCommand in this attachment. Returns
   * KR_ERR_UNSUPPORTED when the current window cannot run it. */
  KrResult (*run_tab_command)(void* self, uint32_t command);
  /* Optional. Ask for a feed address for a new live folder in `space`. The
   * answer is KR_FOLDER_CREATE with KR_LIVE_FOLDER_RSS; closing the editor
   * sends nothing. */
  KrResult (*request_feed_folder)(void* self, KrSpaceId space);
  /* Optional. The stored look, sent before the first layout and whenever it
   * changes. */
  KrResult (*set_interface_theme)(void* self,
                                  const struct KrInterfaceTheme* theme);
  /* Required for KR_LINUX_WINDOW_WAYLAND. Call on the creating UI thread.
   * NULL is allowed inside a module callback, always detaches and returns
   * KR_OK. Call it before invalidating a parent or either xdg role. On
   * return the module has destroyed native popups leaf first, dropped input,
   * IME and frame requests, and ceased using borrowed parent handles. Chrome
   * subsurfaces may remain until the next loop turn for the closing animation.
   * Detaching preserves the model and presentation preference.
   * Outside module callbacks, publish at first configure before the first
   * buffer, and on replacement use a newer generation and the original
   * display. A same-generation record updates geometry and scale. A failed
   * non-NULL update leaves the previous binding in force. Apply updates to
   * every live shell sharing the affected native parent. */
  KrResult (*set_linux_window)(void* self, const struct KrLinuxWindow* window);
  /* Required for KR_LINUX_WINDOW_WAYLAND. The host took the keyboard back for
   * one of its own views, such as the page or its find bar. The compositor
   * sends no event for this, because the parent surface keeps its native focus.
   * Keys and text input already belong to the host when this is called. Treat
   * it as a native focus loss: drop CHROME and TEXT_INPUT, disable text input
   * and end what a focus loss ends. No linux_keyboard_changed(0) is needed in
   * answer. Ignore an older generation, and a call while the page has the
   * keyboard. Called outside module callbacks. */
  void (*linux_keyboard_taken)(void* self, uint64_t generation);
  /* Optional. Answers request_tabs with every tab in the window's order and
   * the active one, zero for none. Replaces the module's list at once: known
   * tabs keep their page color, and missing ones go as through tab_removed.
   * element_size is the stride of tabs. An invalid list changes nothing. */
  KrResult (*set_tabs)(void* self,
                       const struct KrTab* tabs,
                       size_t count,
                       size_t element_size,
                       KrTabId active);
  /* Optional, and needs the host's dialog_action. Shows a dialog, or updates
   * the open one with this id: fields keep their controls by id, and an editor
   * keeps what the user typed unless its value changed since the last call.
   * On an error nothing is shown, and the host shows its own dialog. */
  KrResult (*show_dialog)(void* self, const struct KrDialog* dialog);
  /* The host closed, answered or hid a dialog. Unknown ids are ignored. */
  void (*dismiss_dialog)(void* self, KrDialogId dialog);
  /* Show the bar that searches the page, or update it. One bar per window;
   * it stays until hide_find_bar. Returns KR_ERR_UNSUPPORTED without the host
   * table's find_action. */
  KrResult (*show_find_bar)(void* self, const struct KrFindBar* bar);
  void (*hide_find_bar)(void* self);
  /* Optional. Opens the address field over anchor, which is the bar of one of
   * the pages of a split, for the page that is active now. */
  void (*focus_address_at)(void* self, bool select_all, KrRect anchor);
  /* The large picture of the media view's preview, or 0 when it has none. A
   * call for another item than the current preview is ignored. */
  KrResult (*set_library_media_preview)(void* self,
                                        KrLibraryItemId item,
                                        KrImageId image);
  /* Optional. Replaces the state that the sync settings show. */
  KrResult (*set_sync_state)(void* self, const struct KrSyncState* state);
  /* Optional. What the user can ask next in the shown chat, the best first.
   * Rows are stride bytes apart; count zero removes them. */
  KrResult (*set_agent_suggestions)(void* self,
                                    const struct KrAgentSuggestion* rows,
                                    size_t count,
                                    size_t stride);
  /* Optional. The card that hands the shown chat's task to a program. Null
   * removes it. */
  KrResult (*set_agent_hand_over)(void* self, const struct KrAgentHandOver* card);
  /* Required with agent_program_action, while a program uses the browser. */
  KrResult (*upsert_agent_connection)(void* self,
                                      const struct KrAgentConnection* program);
  KrResult (*remove_agent_connection)(void* self, KrAgentRecordId id);
  /* Required with agent_program_action. The programs on this computer that can
   * use the browser, and those that the user always allows. Rows are stride
   * bytes apart; count zero empties the list. */
  KrResult (*set_agent_programs)(void* self,
                                 const struct KrAgentProgram* rows,
                                 size_t count,
                                 size_t stride);
  /* Optional. Checks a plugin that the user asked the assistant for, and lets
   * the user decide. Copies the record. What comes of it arrives through the
   * browser's report_plugin_draft, never during this call. One at a time. */
  KrResult (*submit_plugin_draft)(void* self,
                                  const struct KrPluginDraft* draft);
  /* Required with submit_plugin_draft. Calls `visit` for each installed plugin
   * that the assistant wrote, before it returns. */
  KrResult (*visit_written_plugins)(void* self,
                                    KrPluginVisitor visit,
                                    void* context);
  /* Required with submit_plugin_draft. What a plugin may hold, written for the
   * assistant. The text stays valid as long as the module is loaded. */
  KrStr (*plugin_guide)(void* self);
  /* Optional. Ctrl+Alt and a letter or digit, which neither the page nor the
   * browser used. Returns whether a plugin has this shortcut. */
  bool (*plugin_key)(void* self, uint32_t key /* ASCII, in capitals */, bool shift);
} KrShellUI;

typedef struct KrCreateParams {
  size_t struct_size;
  uint32_t abi_version; /* KR_UI_ABI_VERSION the host was built with */
  void* parent_window;  /* HWND on Windows, NSView* on macOS */
  const struct KrBrowser* browser;
  /* Optional. Applied while creating native chrome, before the host shows its
   * window. Copied during kr_ui_create; null preserves the default theme. */
  const struct KrTheme* initial_theme;
  /* Optional KR_CREATE_* flags. */
  uint32_t flags;
} KrCreateParams;

/* On Linux, set this in the size-checked flags field and point parent_window
 * at a const KrLinuxWindow, borrowed for kr_ui_create. Its native parent
 * objects remain valid until a successful set_linux_window(NULL) or
 * destroy. Wayland requires the two Linux host callbacks and an out_ui
 * extent that includes set_linux_window. Without the flag, Linux creation
 * returns KR_ERR_UNSUPPORTED without dereferencing parent_window.
 * Windows and macOS retain their existing parent_window types. */
#define KR_CREATE_LINUX_WINDOW (1u << 1)

/* The shell shares a window whose frame, caption and backdrop belong to
 * another shell. It starts hidden; the host presents it with set_presented. */
#define KR_CREATE_HOSTED_SHELL 1u

/* Reports whether this module can run here without creating anything. */
KR_UI_API bool KR_UI_CALL kr_ui_is_supported(uint32_t abi_version);

/* Creates the UI inside params->parent_window and fills *out_ui. ABI v1 is not
 * supported; both host and module must rebuild against v2. Set
 * out_ui->struct_size to the host's sizeof(KrShellUI); at most that many bytes
 * are written. Zero selects the v2 base table ending at pre_translate_message.
 * On failure nothing is created. The host owns failure policy; Krypton requires
 * the module and aborts the affected tabbed window instead of falling back. */
KR_UI_API KrResult KR_UI_CALL kr_ui_create(const KrCreateParams* params,
                                           KrShellUI* out_ui);

/* Human-readable platform name, e.g. "windows-winui3". Static storage. */
KR_UI_API const char* KR_UI_CALL kr_ui_platform_name(void);

/* Optional terminal lifecycle export. Call on the creating UI thread after
 * destroying every shell and before the host UI thread exits. Drains/shuts down
 * a dispatcher owned by this module; never shuts down a host-owned dispatcher.
 * The Windows runtime cannot be recreated or the DLL unloaded afterwards.
 * Returns KR_ERR_INVALID_ARGUMENT while shells are still alive. */
KR_UI_API KrResult KR_UI_CALL kr_ui_shutdown(void);

typedef bool(KR_UI_CALL* KrUiIsSupportedFn)(uint32_t abi_version);
typedef KrResult(KR_UI_CALL* KrUiCreateFn)(const KrCreateParams* params,
                                           KrShellUI* out_ui);
typedef const char*(KR_UI_CALL* KrUiPlatformNameFn)(void);
typedef KrResult(KR_UI_CALL* KrUiShutdownFn)(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KRYPTON_UI_ABI_UI_H_ */
