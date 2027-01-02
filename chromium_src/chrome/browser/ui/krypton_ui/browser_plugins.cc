// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/browser_plugins.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "base/compiler_specific.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/platform_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "krypton_ui/abi.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"

namespace krypton_ui {
namespace {

constexpr base::FilePath::CharType kFolder[] =
    FILE_PATH_LITERAL("Krypton Plugins");
constexpr size_t kMaxProblems = 32;
constexpr size_t kMaxProblemText = 512;

std::string_view Read(KrStr text) {
  // SAFETY: The interface keeps its text readable for the call.
  return text.data ? UNSAFE_BUFFERS(std::string_view(text.data, text.size))
                   : std::string_view();
}

std::string FolderOf(const Profile& profile) {
  return profile.IsRegularProfile()
             ? profile.GetPath().Append(kFolder).AsUTF8Unsafe()
             : std::string();
}

// What is wrong, one line for each.
std::string ReadProblems(const KrPluginDraftReport& report) {
  std::string text = "Nothing was added. Correct this and try again:";
  if (!report.problems || report.problem_size < sizeof(KrPluginProblem)) {
    return text;
  }
  const auto* row = reinterpret_cast<const uint8_t*>(report.problems);
  for (size_t i = 0; i < std::min(report.problem_count, kMaxProblems); ++i) {
    // SAFETY: The interface's rows are `problem_size` bytes apart.
    const auto& problem = *reinterpret_cast<const KrPluginProblem*>(
        UNSAFE_BUFFERS(row + i * report.problem_size));
    const auto part = [](KrStr value) {
      return Read(value).substr(0, kMaxProblemText);
    };
    base::StrAppend(&text,
                    {"\n- ", part(problem.place), ": ", part(problem.message)});
    if (const auto expected = part(problem.expected); !expected.empty()) {
      base::StrAppend(&text, {" (", expected, ")"});
    }
  }
  return text;
}

struct Written {
  std::string_view wanted;
  std::string ids;
  std::string manifest;
};

}  // namespace

BrowserPlugins::BrowserPlugins(Profile& profile, WindowSession& session)
    : profile_(profile), session_(session), folder_(FolderOf(profile)) {}

BrowserPlugins::~BrowserPlugins() = default;

KrStr BrowserPlugins::folder() const {
  return {folder_.data(), folder_.size()};
}

void BrowserPlugins::OpenFolder() {
  if (folder_.empty()) {
    return;
  }
  const auto path = profile_->GetPath().Append(kFolder);
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_BLOCKING},
      base::BindOnce(&base::CreateDirectory, path),
      base::BindOnce(
          [](base::WeakPtr<BrowserPlugins> self, const base::FilePath& path,
             bool exists) {
            if (self && exists) {
              platform_util::OpenItem(&*self->profile_, path,
                                      platform_util::OPEN_FOLDER,
                                      base::DoNothing());
            }
          },
          weak_factory_.GetWeakPtr(), path));
}

bool BrowserPlugins::can_write() const {
  const auto* api = session_->api();
  return api && !folder_.empty() && KR_HAS_SLOT(api, KrShellUI, plugin_guide) &&
         api->submit_plugin_draft && api->visit_written_plugins &&
         api->plugin_guide;
}

std::string BrowserPlugins::Describe(std::string_view id) const {
  if (!can_write()) {
    return "This window can't take plugins.";
  }
  const auto* api = session_->api();
  Written written{.wanted = id};
  const auto visit = [](void* context, const KrPluginManifest* plugin) {
    auto& written = *static_cast<Written*>(context);
    if (!KR_HAS_FIELD(plugin, KrPluginManifest, manifest)) {
      return;
    }
    const auto id = Read(plugin->id);
    base::StrAppend(&written.ids, {written.ids.empty() ? "" : ", ", id});
    if (id == written.wanted) {
      written.manifest = Read(plugin->manifest);
    }
  };
  if (api->visit_written_plugins(api->self, visit, &written) != KR_OK) {
    return "Krypton is still reading its plugins. Try again in a moment.";
  }
  if (id.empty()) {
    return base::StrCat({Read(api->plugin_guide(api->self)),
                         "\n\n## Plugins you wrote\n\n",
                         written.ids.empty() ? "None yet." : written.ids});
  }
  return written.manifest.empty()
             ? base::StrCat({"You wrote no plugin with this ID. There is: ",
                             written.ids.empty() ? "none" : written.ids})
             : std::move(written.manifest);
}

void BrowserPlugins::Write(const std::string& manifest, Answer answer) {
  if (!can_write()) {
    std::move(answer).Run("This window can't take plugins.", true);
    return;
  }
  if (!waiting_.empty()) {
    std::move(answer).Run(
        "The user still looks at the last plugin, in Settings under Plugins.",
        true);
    return;
  }
  const uint64_t id = ++last_id_;
  waiting_.emplace(id, std::move(answer));
  const KrPluginDraft draft{.struct_size = sizeof(draft),
                            .id = id,
                            .manifest = {manifest.data(), manifest.size()},
                            .file_size = sizeof(KrPluginFile)};
  const auto* api = session_->api();
  if (api->submit_plugin_draft(api->self, &draft) != KR_OK) {
    Finish(id, "Krypton couldn't take the plugin.", true);
  }
}

void BrowserPlugins::Report(const KrPluginDraftReport* report) {
  if (!KR_HAS_FIELD(report, KrPluginDraftReport, problem_size) ||
      report->state == KR_PLUGIN_DRAFT_WAITING) {
    return;
  }
  std::string text;
  bool failed = false;
  switch (report->state) {
    case KR_PLUGIN_DRAFT_PROBLEMS:
      text = ReadProblems(*report);
      failed = true;
      break;
    case KR_PLUGIN_DRAFT_KEPT:
      text =
          "The user kept it. It works now, and Settings has it under Plugins.";
      break;
    case KR_PLUGIN_DRAFT_DECLINED:
      text =
          "The user looked at it and doesn't want it. Ask what should be "
          "different before you write another one.";
      break;
    case KR_PLUGIN_DRAFT_REVERTED:
      text =
          "The user tried it and didn't keep it. Ask what should be different "
          "before you write another one.";
      break;
    default:
      text = "Krypton can't take a plugin right now. Try again later.";
      failed = true;
      break;
  }
  // The interface is in the middle of its own work here.
  std::ignore = session_->Defer(
      base::BindOnce(&BrowserPlugins::Finish, weak_factory_.GetWeakPtr(),
                     report->id, std::move(text), failed));
}

bool BrowserPlugins::HandleKey(const ui::Accelerator& key) {
  const auto* api = session_->api();
  const auto code = key.key_code();
  const bool is_letter = code >= ui::VKEY_A && code <= ui::VKEY_Z;
  const bool is_digit = code >= ui::VKEY_0 && code <= ui::VKEY_9;
  return api && key.IsCtrlDown() && key.IsAltDown() && !key.IsCmdDown() &&
         !(key.modifiers() & ui::EF_ALTGR_DOWN) && (is_letter || is_digit) &&
         KR_HAS_SLOT(api, KrShellUI, plugin_key) && api->plugin_key &&
         api->plugin_key(api->self, static_cast<uint32_t>(code),
                         key.IsShiftDown());
}

void BrowserPlugins::Finish(uint64_t id, std::string text, bool failed) {
  auto waiting = waiting_.extract(id);
  if (!waiting.empty()) {
    std::move(waiting.mapped()).Run(std::move(text), failed);
  }
}

bool BrowserAdapter::HandlePluginKey(const ui::Accelerator& key) {
  return !shortcuts_suspended_ && plugins_ && plugins_->HandleKey(key);
}

void BrowserAdapter::BindPlugins(KrBrowser& host) {
  if (!plugins_) {
    plugins_ =
        std::make_unique<BrowserPlugins>(*browser_->GetProfile(), session_);
  }
  host.plugins_folder = [](void* self) noexcept {
    const auto* plugins = static_cast<BrowserAdapter*>(self)->plugins_.get();
    return plugins ? plugins->folder() : KrStr{};
  };
  host.open_plugins_folder = [](void* self) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    std::ignore = owner.session_.Defer(base::BindOnce(
        [](base::WeakPtr<BrowserAdapter> owner) {
          if (owner && owner->plugins_) {
            owner->plugins_->OpenFolder();
          }
        },
        owner.weak_factory_.GetWeakPtr()));
  };
  host.report_plugin_draft = [](void* self,
                                const KrPluginDraftReport* report) noexcept {
    if (auto* plugins = static_cast<BrowserAdapter*>(self)->plugins_.get()) {
      plugins->Report(report);
    }
  };
}

}  // namespace krypton_ui
