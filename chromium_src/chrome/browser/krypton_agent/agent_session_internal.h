#ifndef CHROME_BROWSER_KRYPTON_AGENT_AGENT_SESSION_INTERNAL_H_
#define CHROME_BROWSER_KRYPTON_AGENT_AGENT_SESSION_INTERNAL_H_

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/threading/sequence_bound.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/actor/actor_task.h"
#include "chrome/browser/krypton_agent/agent_component.h"
#include "chrome/browser/krypton_agent/agent_session.h"
#include "chrome/browser/krypton_agent/chat/chat_card.h"
#include "chrome/browser/krypton_agent/chat_store.h"
#include "chrome/browser/krypton_agent/confirmation_gate.h"
#include "chrome/browser/krypton_agent/history_index.h"
#include "chrome/browser/krypton_agent/organization.h"
#include "chrome/browser/krypton_agent/page_reader.h"
#include "chrome/browser/krypton_agent/picture_fetch.h"
#include "chrome/browser/krypton_agent/picture_records.h"
#include "chrome/browser/krypton_agent/privacy_filter.h"
#include "chrome/browser/krypton_agent/question.h"
#include "chrome/browser/krypton_agent/ready_forms.h"
#include "chrome/browser/krypton_agent/session_calls.h"
#include "chrome/browser/krypton_agent/source_records.h"
#include "chrome/browser/krypton_agent/tab_ids.h"
#include "chrome/browser/krypton_agent/tool_pipe.h"
#include "chrome/browser/krypton_agent/ui_state_manager.h"
#include "chrome/browser/krypton_agent/work_tab.h"
#include "components/permissions/permission_request_manager.h"
#include "components/sessions/core/session_id.h"
#include "pdf/buildflags.h"
#include "url/origin.h"

#if BUILDFLAG(ENABLE_PDF)
#include "components/pdf/browser/pdf_document_helper.h"
#endif

namespace history {
class QueryResults;
}

namespace krypton_agent {

class SidecarProcess;

namespace session {

inline constexpr size_t kResponseBytes = 40 * 1024;
// The component takes 120,000. The names of a message's tabs need some of it.
inline constexpr size_t kMaxPromptChars = 116000;

base::DictValue Envelope(std::string_view id);
base::DictValue ProtocolError(std::string_view id,
                              std::string_view code,
                              std::string_view message);
base::DictValue ToolResult(std::string_view id, std::string text, bool error);
std::string_view Field(const base::DictValue& data, std::string_view key);
bool PromptFits(std::string_view text);

}  // namespace session

// One chat of a window. It works in the window's tabs, and ends with it.
//
// A call lives in `running_` under its ID until `Finish` or `Abort` answers it.
// Steps that wait carry a PendingCall, and go on only while `HasCall` still
// knows its ID. `FindTab` looks the tab up again in the same way.
class AgentSession final
    : public WorkTab::Owner,
      public permissions::PermissionRequestManager::Observer {
 public:
  AgentSession(BrowserWindowInterface& window,
               actor::ActorKeyedService& service);
  ~AgentSession() override;

  ChatCard* chat_card() { return chat_card_.get(); }
  // The transcript leaves with it, so the session has ended by then.
  ChatThread TakeThread();
  bool SetChatBounds(BrowserWindowInterface& window, const gfx::Rect& bounds);
  bool OwnsChatWindow(BrowserWindowInterface& window) const;
  bool stopped() const { return stopped_; }
  bool ShowsWorkingOn(const tabs::TabInterface& tab) const;
  void StopTurn();
  const base::FilePath& profile_path() const { return profile_path_; }
  // Has no provider: another program drives the tools on `tab`.
  void StartDevelopment(tabs::TabInterface& tab);
  void StartProduction(SessionOptions&& options, SessionEvent events);
  // Has no provider either, but asks the user like a chat does. Its calls come
  // through HandleMessage().
  void StartProgram(SessionOptions&& options, SessionEvent events);
  void SetLevel(PermissionLevel level);
  void HandleMessage(base::DictValue message, ToolPipe::Reply reply);
  // Names the tabs that come with a message, and lets the chat read them.
  std::string ProviderText(const ChatMessage& message);
  bool SendMessage(ChatMessage message);
  void OnChatsDeleted(const base::ListValue& ids);

 private:
  using PageContent = optimization_guide::AIPageContentResultOrError;
  // Where a call goes on.
  using Next = void (AgentSession::*)(PendingCall);

  // session_state.cc: the window and the life of the session.
  BrowserWindowInterface* window() const { return window_.get(); }
  Profile& profile() const { return *profile_; }
  bool IsRunning() const;
  void OnWindowClosed(BrowserWindowInterface* window);
  void Stop();
  void ClearResearchStorage();
  void ResetIdleTimer();
  void SuggestPrompt(std::string text);

  // session_questions.cc: what a step may do.
  Permission Check(Step step) const;
  // The same for a step that opens `url`, which the user may have approved.
  Permission CheckAddress(Step step, const GURL& url) const;
  PermissionLevel Level() const;
  // Who acts here, and who gets what is read, in the words of a question.
  std::string Actor(bool starts_sentence = false) const;
  std::string Reader() const;
  std::string StepDetail(std::string_view tool, Step step) const;
  bool careful() const { return gate_.requires_confirmation(); }
  bool SiteApproved(const GURL& url) const;
  bool MayRead(const WorkTab& tab) const;
  bool MayUse(const WorkTab& tab) const;
  // Raises the verdict by what a step carries from one site to another.
  void JudgeText(std::string_view text,
                 const url::Origin& destination,
                 Verdict& verdict) const;
  void JudgeAddress(const GURL& address,
                    bool from_link,
                    Verdict& verdict) const;
  Verdict JudgeOpening(const PendingCall& call, const WorkTab* tab);
  Verdict JudgeAction(const PendingCall& call,
                      const WorkTab& tab,
                      const PageOutline& page,
                      const PageTarget* target);
  // Whether the call goes on now. Otherwise this takes the call, answers it or
  // asks, and goes on with `next` after a yes.
  bool MayProceed(PendingCall& call, const Verdict& verdict, Next next);
  void Ask(Question question, base::OnceCallback<void(bool)> answer);
  void OnAnswer(std::string text, bool approved);
  void OnCallAnswered(PendingCall call,
                      Question question,
                      Next next,
                      bool approved);
  void Grant(const PendingCall& call, const Question& question);
  std::string RefusalFor(Step step) const;
  void Deny(const PendingCall& call);

  // session_work_tabs.cc: the tabs of the chat.
  bool IsOpen(const WorkTab& work) const;
  WorkTab* FindTab(std::string_view id) const;
  // The tab of a running call. Without it the call ends here.
  WorkTab* TabOf(const PendingCall& call);
  WorkTab* AdoptTab(tabs::TabInterface& tab, bool opened = false);
  WorkTab* AdoptTab(std::string_view id);
  WorkTab* DefaultTab();
  WorkTab* LastOpenedTab() const;
  WorkTab* OpenTab();
  void PruneTabs();
  bool InWindow(const tabs::TabInterface& tab) const;
  bool IsActiveTab(const WorkTab& tab) const;
  std::string TabTitle(const WorkTab& tab);
  // What the model reads about where the tab is.
  std::string DescribeTab(const WorkTab& tab);
  void OnTabNavigated(WorkTab& tab,
                      content::NavigationHandle& navigation) override;
  void OnTabGoing(const WorkTab& tab) override;
  void OnTabGone(std::string id);
  struct Address {
    GURL url;
    bool from_link = false;
  };
  std::optional<Address> ResolveAddress(std::string_view text, WorkTab* tab);
  std::string LinkId(const GURL& url);

  // session_actor.cc: the browser's own control over one tab at a time.
  bool BindTab(PendingCall& call, WorkTab& tab);
  void OnTabBound(PendingCall call, actor::mojom::ActionResultPtr result);
  bool BindPageGates(content::WebContents& contents);
  bool IsBound(const WorkTab& tab) const;
  void ReleaseTab();
  void ReleaseTabLater();
  void OnReleaseTime();
  void OnActorTaskStateChanged(actor::ActorTask& task);
  void SetActorTabBound(bool bound);
  bool OnAgentNavigation(content::NavigationHandle& navigation,
                         bool redirected);
  void OnAgentNewWindow(const GURL& address);
  bool OnOriginCheck(const url::Origin& origin);
  bool PauseForNativePrompt();
  void BeginHandoff(std::string_view reason, std::string_view call_id);
  void EndHandoff();
  void OnHandoffDecision(std::string call_id, bool done);
  void OnPermissionRequestManagerDestructed() override;
  void OnPromptAdded() override;
  void OnRequestsFinalized() override;

  // session_helper.cc: the component and its provider.
  void OpenToolPipe();
  void OnComponent(
      base::expected<base::FilePath, AgentComponent::Error> result);
  void OnHistoryEncryptor(scoped_refptr<os_crypt_async::Encryptor> encryptor);
  void OnHistoryCreated(std::optional<HistoryContext> context);
  void OnSandbox(std::optional<ProviderSandbox> sandbox);
  void OnEndpoint(ToolPipe::Endpoint endpoint);
  bool SendSidecar(std::string_view method, base::DictValue params);
  void OnSidecarReady(base::DictValue authorization);
  void OnSidecarMessage(base::DictValue message);
  // The component answered "hello".
  void OnWelcome(const base::DictValue* result);
  void OnSessionReady();
  void OnSessionEvent(base::DictValue message);
  // Names the next turn for the component.
  std::string NextTurn();
  void Emit(base::DictValue message);
  void Notify(std::string_view event, std::string_view text);
  // Ends the session and says why.
  void Fail(std::string_view reason);

  // session_chat.cc: the transcript.
  void ToolActivity(RunningCall& call, std::string_view state);
  void RecordHistoryActivity(
      std::optional<ProviderSessionRef> provider_session = std::nullopt);
  // The component found a name for a new chat.
  void NameChat(std::string title);
  void OnTitleEncryptor(std::string title,
                        scoped_refptr<os_crypt_async::Encryptor> encryptor);
  void SaveChat(std::string_view kind, base::DictValue data);
  void ReviewChatLink(const GURL& url);
  void OnChatLinkReviewed(const GURL& url, bool allowed);
  void AddChatPrompt(std::string_view text);
  void BeginChatReply();
  void ExtendChatReply(std::string_view text);
  void AddChatItem(const base::DictValue& data);
  void SetChatEntry(TranscriptEntry entry);
  // Shows a drawing, or a new version of the one that `replaces` names, and
  // ends the call. `source` is what the model wrote, for a drawing of its own.
  void ShowDrawing(const std::string& call_id,
                   std::string html,
                   const std::string& title,
                   int height,
                   std::vector<SourceCitation> links,
                   std::string_view replaces,
                   std::string source = {});
  void AddChatNotice(std::string_view text);
  void FinishChatReply();

  // session_dispatch.cc: calls from the pipe.
  bool CanCall(std::string_view name) const;
  base::ListValue AvailableTools() const;
  // Brings the call into the form of its tool. Answers at once what needs
  // nothing else: a mistake, or the description of a tool.
  std::optional<std::string> PrepareCall(PendingCall& call, bool& error) const;
  bool KnowsCall(std::string_view call_id) const;
  void CancelCall(std::string_view id,
                  std::string_view call_id,
                  ToolPipe::Reply reply);
  void ScheduleNextCall();
  void RunNextCalls();
  bool CanStart(CallLane lane) const;
  void StartCall(QueuedCall queued);
  void Dispatch(PendingCall call);
  void RunSimpleTool(const PendingCall& call);
  void FailQueuedCalls(std::string_view reason);

  bool HasCall(std::string_view call_id) const;
  // The call that has the chat for itself.
  const std::string* AloneCall() const;
  void SetCallDetail(std::string_view call_id, std::string detail);
  void Finish(const std::string& call_id, std::string text, bool error = false);
  void OnCarefulSaved(std::string call_id, std::string text, bool saved);
  void FinishImage(const std::string& call_id,
                   base::Value image,
                   base::ListValue content,
                   base::DictValue details);
  // Ends a call from outside its own steps.
  void Abort(const std::string& call_id, std::string_view message);
  void Answer(const std::string& call_id,
              std::string_view state,
              base::DictValue result);
  void CleanUp(std::string_view call_id, std::string_view tool);

  // act_batch.cc
  void StartBatch(PendingCall call);
  void RunBatchStep();
  void OnBatchStep(std::string call_id, base::DictValue response);
  void FinishBatch(std::string_view problem);

  // session_reading.cc: from a tab to its text.
  void RunPageCall(PendingCall call);
  // Chooses the tab of a call that doesn't have one yet.
  WorkTab* ChooseTab(PendingCall& call);
  void UseTab(PendingCall& call, WorkTab& tab);
  void ShowWhere(const PendingCall& call, const WorkTab& tab);
  void LoadTab(PendingCall call);
  void OnTabLoaded(PendingCall call);
  void ReadTabPage(PendingCall call);
  void OnPageRead(PendingCall call,
                  content::WeakDocumentPtr document,
                  PageContent result);
  PageOutline ReadOutline(
      const WorkTab& tab,
      const optimization_guide::proto::AnnotatedPageContent& proto);
  void NoticeOutline(const PageOutline& page, const GURL& url);
  void RecordSource(WorkTab& tab);
  std::string WrapPageText(const WorkTab& tab, std::string text) const;
  void ShowPage(const PendingCall& call,
                WorkTab& tab,
                size_t start,
                std::string_view lead = {});

  // session_page_actions.cc: from an action to what it changed.
  void OpenPage(PendingCall call);
  void ReviewAction(PendingCall call, WorkTab& tab, PageOutline fresh);
  // Says what is wrong with the elements or values that the call names.
  std::optional<std::string> PrepareAction(PendingCall& call,
                                           const WorkTab& tab,
                                           const PageOutline& fresh);
  void PerformAction(PendingCall call, WorkTab& tab, PageOutline fresh);
  void OnActionComplete(PendingCall call,
                        std::vector<actor::ActionResultWithLatencyInfo> results,
                        actor::TabObservationStrategy observation);
  void ShowActionResult(PendingCall call, WorkTab& tab, PageOutline fresh);
  static bool WaitsForText(const PendingCall& call);
  void Wait(PendingCall call);
  void OnWaited(PendingCall call);
  void CheckWait(PendingCall call, WorkTab& tab, PageOutline fresh);
  std::optional<actor::PinnedHistoryEntry> HistoryEntry(const WorkTab& tab,
                                                        int offset) const;

  // session_page_dialogs.cc
  bool HoldPageDialog();
  void OnPageDialog(std::string call_id);
  // What the open dialog of the page says, empty without one.
  std::string DescribePageDialog();
  void RunPageDialog(PendingCall call);

  // session_tab_context.cc
  void RunTabListCall(PendingCall call);
  void DescribeCurrentTab(const PendingCall& call);

  // session_organization.cc
  void RunOrganization(PendingCall call);
  void ShowOpenedTab(PendingCall call);

  // session_history_access.cc
  void RunHistorySearch(PendingCall call);
  void OnBrowserHistory(PendingCall call, history::QueryResults results);
  void OnChatHistory(PendingCall call, std::optional<base::ListValue> results);

  // session_ready_forms.cc, session_picture_loads.cc
  using PictureData = base::flat_map<int, std::string>;
  using PicturesReady = base::OnceCallback<void(PictureData)>;
  void ShowReadyForm(PendingCall call);
  void PublishReadyForm(std::string call_id,
                        ReadyForm form,
                        std::string replaces,
                        std::vector<SourceCitation> links,
                        PictureData images);
  void ResolvePictures(std::string call_id,
                       std::vector<int> numbers,
                       PicturesReady completion);
  void OnPictureResolved(std::string call_id, int number, std::string data_url);

  // session_visuals.cc
  void RunHtmlTool(PendingCall call);
  void PublishHtmlWithPictures(std::string call_id,
                               base::DictValue arguments,
                               std::vector<SourceCitation> links,
                               PictureData images);
  // Applies `edits` to an earlier drawing. Returns what is wrong, or nothing.
  std::string EditDrawing(base::DictValue& arguments) const;
  // A drawing by its name, such as D1.
  std::optional<size_t> FindDrawing(std::string_view name) const;
  void OnHtmlPreview(std::string call_id, base::DictValue result);
  // The model sees what the user sees, with what went wrong in it.
  void OnDrawingPicture(std::string call_id,
                        std::string name,
                        base::DictValue result);
  // `page_height` is 0 where the reading doesn't say it.
  void CapturePage(const PendingCall& call, WorkTab& tab, int page_height);
  void OnPagePixels(std::string call_id,
                    std::string tab_id,
                    content::WeakDocumentPtr document,
                    base::expected<const SkBitmap*, std::string> pixels);
  void OnPageImageEncoded(std::string call_id,
                          std::string tab_id,
                          std::string data);

  // session_plugins.cc
  void RunPluginTool(const PendingCall& call);
  void OnPluginDecided(std::string call_id, std::string answer, bool failed);

  // session_save_pdf.cc
  void SavePdf(const PendingCall& call, WorkTab& tab);

  // session_research.cc, session_research_pages.cc
  void RunResearch(PendingCall call);
  bool IsCurrentResearch(std::string_view call_id) const;
  void ResearchFailure(ResearchItem& item, std::string_view reason);
  void DispatchResearch();
  Verdict JudgeResearch(const ResearchItem& item) const;
  void OnResearchNavigationReview(std::string call_id,
                                  size_t index,
                                  std::string site,
                                  bool approved);
  void PrepareResearchLoad(size_t index);
  void AskForSignIn(size_t index);
  void OnResearchSignInReview(std::string call_id, SignInDecision decision);
  bool CheckResearchRedirect(const GURL& destination);
  void StartResearchLoad(size_t index);
  void FinishResearchItem(size_t index);
  void OnResearchLoaded(std::string call_id,
                        size_t index,
                        ResearchLoad::Result result);
  void ReadResearchPage(std::string call_id, size_t index);
  void OnResearchPageRead(std::string call_id,
                          size_t index,
                          PageContent result);
  // A search that came back without results. Returns whether it goes on.
  bool RetrySearch(size_t index);
  void FormatResearchPage(bool search,
                          const GURL& address,
                          const PageOutline& page,
                          ResearchResult& output);
  void SaveResearchResult(size_t index,
                          const GURL& address,
                          ResearchResult output);
  void CompleteResearch();
  void SendResearchRows(const std::string& call_id);

  // session_research_pdf.cc
  void ReadResearchPdf(std::string call_id,
                       size_t index,
                       content::WebContents& contents);
#if BUILDFLAG(ENABLE_PDF)
  ResearchItem* FindResearchPdf(std::string_view call_id, size_t index);
  void OnResearchPdfTimeout(std::string call_id, size_t index);
  pdf::PDFDocumentHelper* ResearchPdfHelper(ResearchItem& item);
  void OnResearchPdfReady(std::string call_id, size_t index);
  void OnResearchPdfHasText(std::string call_id, size_t index, bool has_text);
  void OnResearchPdfPageCount(std::string call_id,
                              size_t index,
                              pdf::mojom::PdfListener::GetPdfBytesStatus status,
                              const std::vector<uint8_t>& bytes,
                              uint32_t count);
  void ReadNextResearchPdfPage(std::string call_id,
                               size_t index,
                               int32_t page,
                               int32_t count,
                               ResearchResult output);
  void OnResearchPdfText(std::string call_id,
                         size_t index,
                         int32_t page,
                         int32_t count,
                         ResearchResult output,
                         const std::u16string& content);
#endif

  // The window and the profile.
  const base::WeakPtr<BrowserWindowInterface> window_;
  const SessionID window_id_;
  raw_ptr<Profile> profile_;  // Null once the session has stopped.
  base::CallbackListSubscription window_closed_;
  const base::WeakPtr<actor::ActorKeyedService> service_;
  base::FilePath profile_path_;
  std::string space_id_;
  bool stopped_ = false;
  base::OneShotTimer idle_;

  // What the user allowed for the whole chat.
  ConfirmationGate gate_;
  std::set<std::string, std::less<>> approved_sites_;
  std::optional<bool> tab_list_consent_;
  std::optional<bool> history_consent_;
  // Questions on screen by their text, with everyone who waits for the answer.
  std::map<std::string, std::vector<base::OnceCallback<void(bool)>>> questions_;

  // Tabs.
  TabIds tab_ids_;
  Organization organization_{tab_ids_};
  std::vector<std::unique_ptr<WorkTab>> work_tabs_;
  std::string current_tab_;  // The ID that calls without one mean.
  std::string last_opened_tab_;
  // The addresses that the model knows from the messages, by tab ID.
  std::map<std::string, GURL> named_tabs_;

  // The tab under the browser's control.
  UiStateManager ui_;
  actor::TaskId task_id_;
  base::CallbackListSubscription task_state_observation_;
  std::string bound_tab_;
  bool actor_tab_bound_ = false;
  std::string acting_call_;  // The call whose action runs right now.
  base::OneShotTimer release_;
  base::WeakPtr<content::WebContents> gated_contents_;
  base::ScopedObservation<permissions::PermissionRequestManager,
                          permissions::PermissionRequestManager::Observer>
      permissions_observation_{this};
  // The running action may open this site, or any other one after the user said
  // yes to it. That holds for one navigation with its redirects.
  std::string opening_site_;
  bool may_leave_site_ = false;
  std::optional<int64_t> opening_navigation_;
  std::optional<url::Origin> passed_origin_;
  GURL new_window_;  // The running action wanted to open it.
  bool handed_off_ = false;
  std::string handoff_call_;  // The call that waits for the user, if one does.
  // The user decided while the page's own question was still open.
  base::OnceClosure pending_handoff_;
  std::string shown_dialog_;

  // Calls.
  std::deque<QueuedCall> queued_calls_;
  std::map<std::string, RunningCall, std::less<>> running_;
  std::optional<BatchCall> batch_;
  bool dispatch_pending_ = false;
  base::ScopedClosureRunner capture_activity_;
  base::OneShotTimer capture_timeout_;
  base::CancelableTaskTracker history_query_;

  // What the chat read.
  PrivacyFilter filter_;
  SourceRecords sources_;
  PictureRecords pictures_;
  base::flat_map<int, std::unique_ptr<PictureFetch>> picture_loads_;
  PictureData picture_output_;
  PicturesReady pictures_ready_;
  std::set<GURL> warned_user_content_;

  // Searches and background pages.
  using ResearchKey = std::pair<bool, GURL>;
  std::unique_ptr<ResearchBatch> research_batch_;
  std::map<ResearchKey, ResearchResult> research_cache_;
  std::map<ResearchKey, GURL> research_cache_aliases_;
  std::vector<GURL> links_;  // L1 is the first.
  std::map<GURL, size_t> link_numbers_;
  std::set<GURL> research_sign_in_walls_;
  std::set<std::string, std::less<>> research_sign_in_grants_;
  std::set<std::string, std::less<>> research_sign_in_denials_;
  std::string research_partition_;
  std::string research_continuation_;
  size_t research_offset_ = 0;
  std::vector<std::string> research_output_;

  // The component.
  AgentComponent component_;
  std::optional<SessionOptions> options_;
  std::optional<ProviderSandbox> sandbox_;
  std::optional<HistoryContext> history_context_;
  SessionEvent events_;
  base::FilePath component_path_;
  ToolPipe::Endpoint endpoint_;
  std::unique_ptr<ToolPipe> pipe_;
  std::unique_ptr<SidecarProcess> sidecar_;
  base::OneShotTimer handshake_;
  std::string session_id_;
  base::DictValue launch_authorization_;
  int message_id_ = 0;
  int turn_ = 0;
  bool hello_ = false;
  bool session_ready_ = false;
  bool careful_saved_ = false;

  // The transcript.
  std::unique_ptr<ChatCard> chat_card_;
  // Saves the chat's text. A temporary chat has none.
  base::SequenceBound<ChatWriter> chat_writer_;
  std::string chat_reply_;
  std::string chat_reply_id_;
  std::vector<TranscriptEntry> chat_entries_;  // Of the current reply.
  struct Drawing {
    std::string id;    // The card's.
    std::string html;  // As the model wrote it. Empty for a ready form.
  };
  std::vector<Drawing> drawings_;  // D1 is the first.
  int tool_count_ = 0;
  int chat_sequence_ = 0;
  // The transcript came with the first message on it.
  bool prompt_shown_ = false;
  bool chat_link_pending_ = false;

  base::WeakPtrFactory<AgentSession> weak_factory_{this};
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_AGENT_SESSION_INTERNAL_H_
