// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_programs.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/krypton_agent/agent_component.h"
#include "chrome/browser/krypton_agent/choice_prefs.h"
#include "chrome/browser/krypton_agent/permission_level.h"
#include "chrome/browser/krypton_agent/programs/program_prefs.h"
#include "chrome/browser/krypton_agent/programs/program_setup.h"
#include "chrome/browser/krypton_agent/programs/program_start.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/agent_chat.h"
#include "chrome/browser/ui/krypton_ui/agent_provider_record.h"
#include "chrome/browser/ui/krypton_ui/agent_providers.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "krypton_ui/abi/ui.h"
#include "third_party/icu/source/common/unicode/uchar.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"

namespace krypton_ui {

using krypton_agent::PermissionLevel;
using krypton_agent::ProgramIdentity;
using krypton_agent::Programs;
using records::Fits;
using records::Flag;
using records::IsSet;
using records::Text;
using records::ToKr;

namespace {

constexpr size_t kMaxTaskBytes = 32 * 1024;

uint32_t AccessOf(PermissionLevel level) {
  switch (level) {
    case PermissionLevel::kReadOnly:
      return KR_AGENT_PROGRAM_READS;
    case PermissionLevel::kAskFirst:
      return KR_AGENT_PROGRAM_ASKS;
    case PermissionLevel::kAuto:
    case PermissionLevel::kFullAccess:
      return KR_AGENT_PROGRAM_ACTS;
  }
}

std::optional<PermissionLevel> ReadAccess(uint32_t access) {
  switch (access) {
    case KR_AGENT_PROGRAM_READS:
      return PermissionLevel::kReadOnly;
    case KR_AGENT_PROGRAM_ASKS:
      return PermissionLevel::kAskFirst;
    case KR_AGENT_PROGRAM_ACTS:
      return PermissionLevel::kAuto;
    default:
      return std::nullopt;
  }
}

// The user reads the whole task before it goes out, so nothing in it may be
// invisible. Lines stay.
std::string VisibleTask(std::string_view text) {
  auto task = base::UTF8ToUTF16(text);
  std::erase_if(task, [](char16_t c) {
    const auto kind = u_charType(c);
    return c != u'\n' && c != u'\t' &&
           (kind == U_CONTROL_CHAR || kind == U_FORMAT_CHAR ||
            kind == U_PRIVATE_USE_CHAR || kind == U_LINE_SEPARATOR ||
            kind == U_PARAGRAPH_SEPARATOR);
  });
  base::TrimWhitespace(task, base::TRIM_ALL, &task);
  return base::UTF16ToUTF8(task);
}

KrAgentProgram Row(KrAgentRecordId id,
                   std::string_view name,
                   std::string_view icon,
                   const std::string& path) {
  return {.struct_size = sizeof(KrAgentProgram),
          .id = id,
          .name = ToKr(name),
          .icon = ToKr(icon),
          .path = ToKr(path)};
}

}  // namespace

AgentPrograms::AgentPrograms(BrowserWindowInterface& window,
                             AgentUi& ui,
                             AgentProviders& providers,
                             AgentChat& chat)
    : window_(window),
      ui_(ui),
      providers_(providers),
      chat_(chat),
      requests_(*window.GetProfile(), ui, *this, AgentRequests::Of::kPrograms) {
}

AgentPrograms::~AgentPrograms() {
  weak_factory_.InvalidateWeakPtrs();
  if (added_) {
    Programs::Get().RemoveWindow(*this);
  }
}

BrowserWindowInterface& AgentPrograms::browser() {
  return *window_;
}

PrefService& AgentPrograms::prefs() const {
  return *window_->GetProfile()->GetPrefs();
}

bool AgentPrograms::enabled() const {
  const auto* ui = ui_->overview();
  return window_->GetProfile()->IsRegularProfile() &&
         krypton_agent::IsProductionAgentEnabled() &&
         KR_HAS_SLOT(ui, KrShellUI, set_agent_programs) &&
         ui->set_agent_programs;
}

void AgentPrograms::Update() {
  const bool on = enabled();
  if (std::exchange(added_, on) != on) {
    if (on) {
      Programs::Get().AddWindow(*this);
    } else {
      Programs::Get().RemoveWindow(*this);
    }
  }
  if (!on) {
    requests_.Clear();
    waiting_.reset();
    HideCard();
    listing_ = false;
    OnConnectionsChanged();
  }
}

void AgentPrograms::OnPrefsChanged() {
  if (added_) {
    Programs::Get().Update();
    PublishList();
  }
}

void AgentPrograms::OnProvidersListed(bool listed) {
  if (!added_) {
    return;
  }
  if (auto waiting = std::exchange(waiting_, std::nullopt)) {
    Offer(std::move(waiting->task), std::move(waiting->reason), waiting->flags);
  }
  if (listed && listing_) {
    List();
  }
}

std::vector<AgentPrograms::Startable> AgentPrograms::Installed() const {
  std::vector<Startable> programs;
  for (const auto& [id, record] : providers_->records()) {
    auto launch = IsSet(record, "installed") ? provider::LaunchRequest(record)
                                             : std::nullopt;
    const auto* known =
        launch ? krypton_agent::FindKnownDriver(launch->program.driver)
               : nullptr;
    if (known) {
      programs.push_back({id, std::string(known->name),
                          std::string(known->icon),
                          std::move(launch->program)});
    }
  }
  return programs;
}

const AgentPrograms::Startable* AgentPrograms::FindProgram(
    const std::vector<Startable>& programs,
    KrAgentRecordId id) const {
  const auto found = std::ranges::find(programs, id, &Startable::id);
  return found == programs.end() ? nullptr : &*found;
}

// The card:

void AgentPrograms::Suggest(const std::string& reason) {
  if (!added_ || card_ || !chat_->id() || settled_chat_ == chat_->id() ||
      !prefs().GetBoolean(krypton_agent::kSuggestHandOver)) {
    return;
  }
  const auto programs = Installed();
  if (std::ranges::any_of(programs, [](const Startable& program) {
        return krypton_agent::CanStartProgram(program.program.driver);
      })) {
    Offer(chat_->TaskSoFar().text, reason, KR_AGENT_HAND_OVER_SUGGESTED);
  }
}

void AgentPrograms::Offer(std::string task,
                          std::string reason,
                          uint32_t flags) {
  Card card{.id = ++last_card_,
            .flags = flags,
            .reason = std::move(reason),
            .task = VisibleTask(task),
            .folder = prefs().GetFilePath(krypton_agent::kWorkFolder)};
  if (!providers_->listed() && providers_->Prepare()) {
    // Only the component knows where the programs are.
    waiting_ = std::move(card);
    return;
  }
  if (card.folder.empty()) {
    card.folder = krypton_agent::DefaultWorkFolder();
  }
  card_ = std::move(card);
  ShowCard();
}

void AgentPrograms::ShowCard() {
  const auto* ui = ui_->overview();
  if (!card_ || !KR_HAS_SLOT(ui, KrShellUI, set_agent_hand_over) ||
      !ui->set_agent_hand_over) {
    return;
  }
  const auto installed = Installed();
  std::vector<std::string> paths;
  paths.reserve(installed.size());
  std::vector<KrAgentProgram> rows;
  for (const auto& program : installed) {
    if (krypton_agent::CanStartProgram(program.program.driver)) {
      paths.push_back(program.program.executable.AsUTF8Unsafe());
      rows.push_back(Row(program.id, program.name, program.icon, paths.back()));
    }
  }
  if (!card_->program) {
    // The one that answers in this chat fits best.
    const auto same =
        std::ranges::find(rows, chat_->provider(), &KrAgentProgram::id);
    card_->program = same != rows.end() ? same->id
                     : rows.empty()     ? 0
                                        : rows.front().id;
  }
  const auto folder = card_->folder.AsUTF8Unsafe();
  const KrAgentHandOver card{.struct_size = sizeof(KrAgentHandOver),
                             .id = card_->id,
                             .flags = card_->flags,
                             .program = card_->program,
                             .reason = ToKr(card_->reason),
                             .task = ToKr(card_->task),
                             .folder = ToKr(folder),
                             .programs = rows.data(),
                             .program_count = rows.size(),
                             .program_size = sizeof(KrAgentProgram)};
  ui->set_agent_hand_over(ui->self, &card);
  if (!ui_->visible()) {
    ui_->Show(/*focus=*/false);
  }
}

void AgentPrograms::HideCard() {
  if (!std::exchange(card_, std::nullopt)) {
    return;
  }
  const auto* ui = ui_->overview();
  if (KR_HAS_SLOT(ui, KrShellUI, set_agent_hand_over) &&
      ui->set_agent_hand_over) {
    ui->set_agent_hand_over(ui->self, nullptr);
  }
}

bool AgentPrograms::Start(const KrAgentProgramAction& action) {
  const auto level = ReadAccess(action.access);
  const auto installed = Installed();
  const auto* program = FindProgram(installed, action.program);
  auto text = VisibleTask(Text(action.task));
  if (!card_ || card_->id != action.id ||
      (card_->flags & KR_AGENT_HAND_OVER_STARTING) || !level || !program ||
      !krypton_agent::CanStartProgram(program->program.driver) ||
      text.empty() || text.size() > kMaxTaskBytes) {
    return false;
  }
  krypton_agent::HandOverOrder order{.program = program->program,
                                     .name = program->name,
                                     .icon = program->icon,
                                     .folder = card_->folder,
                                     .level = *level,
                                     .task = chat_->TaskSoFar()};
  order.task.text = text;
  auto& tabs = order.task.context_tabs;
  // The page on screen belongs to the task when the user hands it over there.
  if (auto* active = window_->GetActiveTabInterface()) {
    auto page = krypton_agent::ContextTab::Capture(*active, *window_);
    if (page && !std::ranges::contains(tabs, page->tab,
                                       &krypton_agent::ContextTab::tab)) {
      tabs.insert(tabs.begin(), std::move(*page));
    }
  }
  card_->flags = KR_AGENT_HAND_OVER_STARTING;
  card_->program = program->id;
  card_->task = std::move(text);
  ShowCard();
  Programs::Get().HandOver(
      *this, std::move(order),
      base::BindOnce(&AgentPrograms::OnStarted, weak_factory_.GetWeakPtr(),
                     card_->id, program->name));
  return true;
}

void AgentPrograms::OnStarted(KrAgentRecordId card,
                              std::string name,
                              bool started) {
  if (!card_ || card_->id != card) {
    return;
  }
  if (!started) {
    card_->flags = KR_AGENT_HAND_OVER_FAILED;
    ShowCard();
    return;
  }
  HideCard();
  settled_chat_ = chat_->id();
  chat_->HandedOver(name);
}

bool AgentPrograms::ChooseFolder(KrAgentRecordId card) {
  auto* tab = window_->GetActiveTabInterface();
  return card_ && card_->id == card && tab && tab->GetContents() &&
         folder_picker_.Open(
             *tab->GetContents(),
             krypton_agent::SkillImportPicker::Kind::kWorkFolder,
             base::BindOnce(&AgentPrograms::OnFolder,
                            weak_factory_.GetWeakPtr(), card));
}

void AgentPrograms::OnFolder(KrAgentRecordId card, base::FilePath folder) {
  if (folder.empty() || !card_ || card_->id != card) {
    return;
  }
  prefs().SetFilePath(krypton_agent::kWorkFolder, folder);
  card_->folder = std::move(folder);
  ShowCard();
}

// What a program asks:

void AgentPrograms::AskAboutProgram(
    int connection,
    const ProgramIdentity& program,
    base::OnceCallback<void(krypton_agent::ProgramAnswer)> answer) {
  requests_.AskConnect(
      program, std::move(answer),
      {static_cast<KrAgentRecordId>(connection), program.name});
}

void AgentPrograms::BindQuestions(int connection,
                                  const std::string& program,
                                  krypton_agent::SessionOptions& options) {
  const auto weak = weak_factory_.GetWeakPtr();
  const AgentRequests::Asker asker{static_cast<KrAgentRecordId>(connection),
                                   program};
  options.review = base::BindRepeating(
      [](base::WeakPtr<AgentPrograms> self, const AgentRequests::Asker& asker,
         base::DictValue action, AgentRequests::Decision decision) {
        if (self) {
          self->requests_.AskAction(action, std::move(decision), asker);
        } else {
          std::move(decision).Run(false);
        }
      },
      weak, asker);
  options.handoff = base::BindRepeating(
      [](base::WeakPtr<AgentPrograms> self, const AgentRequests::Asker& asker,
         std::string reason, std::string page,
         AgentRequests::Decision decision) {
        if (self) {
          self->requests_.AskHandoff(reason, page, std::move(decision), asker);
        } else {
          std::move(decision).Run(false);
        }
      },
      weak, asker);
  options.review_sign_in = base::BindRepeating(
      [](base::WeakPtr<AgentPrograms> self, const AgentRequests::Asker& asker,
         std::string site, AgentRequests::SignInAnswer answer) {
        if (self) {
          self->requests_.AskSignIn(std::move(site), std::move(answer), asker);
        } else {
          std::move(answer).Run(krypton_agent::SignInDecision::kDeny);
        }
      },
      weak, asker);
}

void AgentPrograms::DropQuestions(int connection) {
  requests_.Clear(static_cast<KrAgentRecordId>(connection));
}

void AgentPrograms::OnConnectionsChanged() {
  const auto* ui = ui_->overview();
  if (!KR_HAS_SLOT(ui, KrShellUI, upsert_agent_connection) ||
      !ui->upsert_agent_connection || !ui->remove_agent_connection) {
    return;
  }
  std::map<int, base::DictValue> next;
  if (added_) {
    for (const auto& connection :
         Programs::Get().Connections(*window_->GetProfile())) {
      const bool here = connection.window == &*window_;
      next.emplace(
          connection.id,
          base::DictValue()
              .Set("name", connection.name)
              .Set("icon", connection.icon)
              .Set("path", connection.path.AsUTF8Unsafe())
              .Set("activity", connection.activity)
              .Set("access", static_cast<int>(AccessOf(connection.level)))
              .Set("flags",
                   static_cast<int>(
                       Flag(connection.working, KR_AGENT_CONNECTION_WORKING) |
                       Flag(connection.handed_over,
                            KR_AGENT_CONNECTION_HANDED_OVER) |
                       Flag(!here, KR_AGENT_CONNECTION_ELSEWHERE))));
    }
  }
  for (const auto& [id, record] : published_) {
    if (!next.contains(id)) {
      ui->remove_agent_connection(ui->self, id);
    }
  }
  for (const auto& [id, record] : next) {
    const auto known = published_.find(id);
    if (known != published_.end() && known->second == record) {
      continue;
    }
    const KrAgentConnection connection{
        .struct_size = sizeof(KrAgentConnection),
        .id = static_cast<KrAgentRecordId>(id),
        .flags = static_cast<uint32_t>(record.FindInt("flags").value_or(0)),
        .access = static_cast<uint32_t>(record.FindInt("access").value_or(0)),
        .name = ToKr(Text(record, "name")),
        .icon = ToKr(Text(record, "icon")),
        .path = ToKr(Text(record, "path")),
        .activity = ToKr(Text(record, "activity"))};
    ui->upsert_agent_connection(ui->self, &connection);
  }
  published_ = std::move(next);
}

// The list in the settings:

void AgentPrograms::List() {
  listing_ = true;
  if (!providers_->listed()) {
    providers_->Prepare();
  }
  std::vector<std::string> unknown;
  for (const auto& program : Installed()) {
    auto path = program.program.executable.AsUTF8Unsafe();
    if (!identities_.contains(path)) {
      unknown.push_back(std::move(path));
    }
  }
  PublishList();
  if (unknown.empty()) {
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()},
      base::BindOnce(
          [](std::vector<std::string> paths) {
            std::vector<std::pair<std::string, ProgramIdentity>> found;
            for (auto& path : paths) {
              auto identity = krypton_agent::IdentifyProgramFile(
                  base::FilePath::FromUTF8Unsafe(path));
              found.emplace_back(std::move(path), std::move(identity));
            }
            return found;
          },
          std::move(unknown)),
      base::BindOnce(&AgentPrograms::OnIdentified, weak_factory_.GetWeakPtr()));
}

void AgentPrograms::OnIdentified(
    std::vector<std::pair<std::string, ProgramIdentity>> found) {
  for (auto& [path, identity] : found) {
    identities_.insert_or_assign(path, std::move(identity));
  }
  PublishList();
}

void AgentPrograms::PublishList() {
  const auto* ui = ui_->overview();
  if (!listing_ || !KR_HAS_SLOT(ui, KrShellUI, set_agent_programs) ||
      !ui->set_agent_programs) {
    return;
  }
  const auto installed = Installed();
  auto allowed = krypton_agent::GetAllowedPrograms(prefs());
  std::vector<std::string> paths;
  paths.reserve(installed.size());
  std::vector<KrAgentProgram> rows;
  const auto allow = [](KrAgentProgram& row,
                        const krypton_agent::AllowedProgram& program) {
    row.flags |= KR_AGENT_PROGRAM_ALLOWED;
    row.access = AccessOf(program.level);
  };
  for (const auto& program : installed) {
    const auto& path =
        paths.emplace_back(program.program.executable.AsUTF8Unsafe());
    auto& row = rows.emplace_back(
        Row(ids_.For(path), program.name, program.icon, path));
    const auto change = changes_.find(path);
    row.flags =
        Flag(krypton_agent::HasProgramTools(prefs(), path),
             KR_AGENT_PROGRAM_HAS_TOOLS) |
        Flag(krypton_agent::CanChangeTools(program.program.driver),
             KR_AGENT_PROGRAM_TAKES_TOOLS) |
        Flag(change != changes_.end() && change->second == Change::kRuns,
             KR_AGENT_PROGRAM_CHANGING) |
        Flag(change != changes_.end() && change->second == Change::kFailed,
             KR_AGENT_PROGRAM_CHANGE_FAILED);
    const auto identity = identities_.find(path);
    if (identity == identities_.end()) {
      continue;
    }
    row.signer = ToKr(identity->second.signer);
    const auto entry = std::ranges::find(allowed, identity->second.key,
                                         &krypton_agent::AllowedProgram::key);
    if (entry != allowed.end()) {
      allow(row, *entry);
    }
  }
  for (const auto& program : allowed) {
    const bool shown = std::ranges::any_of(identities_, [&](const auto& known) {
      return known.second.key == program.key &&
             std::ranges::contains(paths, known.first);
    });
    if (!shown) {
      auto& row = rows.emplace_back(
          Row(ids_.For(program.key), program.name, program.icon, program.path));
      row.signer = ToKr(program.signer);
      allow(row, program);
    }
  }
  ui->set_agent_programs(ui->self, rows.data(), rows.size(),
                         sizeof(KrAgentProgram));
}

bool AgentPrograms::ChangeTools(KrAgentRecordId id, bool add) {
  const auto installed = Installed();
  const auto program = std::ranges::find_if(installed, [&](const auto& entry) {
    return ids_.Find(entry.program.executable.AsUTF8Unsafe()) == id;
  });
  if (!id || program == installed.end() ||
      !krypton_agent::CanChangeTools(program->program.driver)) {
    return false;
  }
  const auto path = program->program.executable.AsUTF8Unsafe();
  const auto running = changes_.find(path);
  if (running != changes_.end() && running->second == Change::kRuns) {
    return false;
  }
  changes_.insert_or_assign(path, Change::kRuns);
  PublishList();
  Programs::Get().WithConnector(base::BindOnce(
      [](krypton_agent::ProviderProgram program, bool add,
         base::OnceCallback<void(bool)> done, const base::FilePath& connector) {
        base::ThreadPool::PostTaskAndReplyWithResult(
            FROM_HERE, {base::MayBlock()},
            base::BindOnce(&krypton_agent::ChangeTools, std::move(program),
                           connector, add),
            std::move(done));
      },
      program->program, add,
      base::BindOnce(&AgentPrograms::OnToolsChanged, weak_factory_.GetWeakPtr(),
                     path, add)));
  return true;
}

void AgentPrograms::OnToolsChanged(std::string path, bool add, bool done) {
  // A removal also fails where the user took the tools out themselves.
  if (done || !add) {
    changes_.erase(path);
    krypton_agent::SetProgramTools(prefs(), path, add);
  } else {
    changes_.insert_or_assign(path, Change::kFailed);
  }
  PublishList();
}

std::optional<krypton_agent::AllowedProgram> AgentPrograms::FindAllowed(
    KrAgentRecordId id) const {
  for (auto& program : krypton_agent::GetAllowedPrograms(prefs())) {
    const bool named = ids_.Find(program.key) == id ||
                       std::ranges::any_of(identities_, [&](const auto& known) {
                         return known.second.key == program.key &&
                                ids_.Find(known.first) == id;
                       });
    if (id && named) {
      return std::move(program);
    }
  }
  return std::nullopt;
}

bool AgentPrograms::SetAccess(const KrAgentProgramAction& action) {
  const auto level = ReadAccess(action.access);
  if (!level) {
    return false;
  }
  if (action.id) {
    Programs::Get().SetLevel(static_cast<int>(action.id), *level);
    return true;
  }
  auto program = FindAllowed(action.program);
  if (!program) {
    return false;
  }
  program->level = *level;
  krypton_agent::SetAllowedProgram(prefs(), *program);
  Programs::Get().SetLevelOf(program->key, *level);
  return true;
}

bool AgentPrograms::Forget(KrAgentRecordId id) {
  const auto program = FindAllowed(id);
  if (program) {
    krypton_agent::ForgetProgram(prefs(), program->key);
    Programs::Get().DisconnectAll(program->key);
  }
  return program.has_value();
}

void AgentPrograms::CopySetup() {
  Programs::Get().WithConnector(base::BindOnce(
      [](base::WeakPtr<AgentPrograms> self, const base::FilePath& connector) {
        const auto* ui =
            self && !connector.empty() ? self->ui_->overview() : nullptr;
        if (!ui) {
          return;
        }
        ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
            .WriteText(
                base::UTF8ToUTF16(krypton_agent::ToolsForSettings(connector)));
        if (KR_HAS_SLOT(ui, KrShellUI, show_notification) &&
            ui->show_notification) {
          ui->show_notification(
              ui->self,
              ToKr("Copied. Paste it into the program's MCP settings."));
        }
      },
      weak_factory_.GetWeakPtr()));
}

KrResult AgentPrograms::Act(const KrAgentProgramAction* action) {
  if (!KR_HAS_FIELD(action, KrAgentProgramAction, task) ||
      !Fits(action->task, kMaxTaskBytes)) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  if (!added_) {
    return KR_ERR_UNSUPPORTED;
  }
  const auto done = [](bool ok) {
    return ok ? KR_OK : KR_ERR_INVALID_ARGUMENT;
  };
  switch (action->kind) {
    case KR_AGENT_PROGRAM_OFFER: {
      std::string task(Text(action->task));
      const auto asked = chat_->TaskSoFar().text;
      if (!asked.empty()) {
        task = task.empty() ? asked : base::StrCat({asked, "\n\n", task});
      }
      Offer(std::move(task), {}, 0);
      return KR_OK;
    }
    case KR_AGENT_PROGRAM_START:
      return done(Start(*action));
    case KR_AGENT_PROGRAM_STAY:
      if (!card_ || card_->id != action->id) {
        return KR_ERR_INVALID_ARGUMENT;
      }
      settled_chat_ = chat_->id();
      HideCard();
      return KR_OK;
    case KR_AGENT_PROGRAM_CHOOSE_FOLDER:
      return done(ChooseFolder(action->id));
    case KR_AGENT_PROGRAM_DISCONNECT:
      Programs::Get().Disconnect(static_cast<int>(action->id));
      return KR_OK;
    case KR_AGENT_PROGRAM_LIST:
      List();
      return KR_OK;
    case KR_AGENT_PROGRAM_ADD_TOOLS:
      return done(ChangeTools(action->program, /*add=*/true));
    case KR_AGENT_PROGRAM_REMOVE_TOOLS:
      return done(ChangeTools(action->program, /*add=*/false));
    case KR_AGENT_PROGRAM_FORGET:
      return done(Forget(action->program));
    case KR_AGENT_PROGRAM_SET_ACCESS:
      return done(SetAccess(*action));
    case KR_AGENT_PROGRAM_COPY_SETUP:
      CopySetup();
      return KR_OK;
    default:
      return KR_ERR_INVALID_ARGUMENT;
  }
}

}  // namespace krypton_ui
