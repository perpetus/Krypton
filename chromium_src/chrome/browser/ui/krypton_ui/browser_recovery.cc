// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include <tuple>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/strings/string_util.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/browser_dialogs.h"
#include "chrome/browser/ui/krypton_ui/native_find_bar.h"
#include "chrome/browser/ui/krypton_ui/problem_dialogs.h"
#include "chrome/browser/ui/krypton_ui/problem_report.h"
#include "chrome/browser/ui/krypton_ui/problem_store.h"
#include "krypton_ui/abi.h"

namespace krypton_ui {

void BrowserAdapter::BindRecovery(KrBrowser& host) {
  host.report_problem = [](void* self, const KrProblemReport* record) noexcept {
    auto report = CopyProblemReport(record);
    if (!report) {
      return;
    }
    LOG(ERROR) << "KryptonUI failed at " << report->location << ": "
               << report->summary << "\n"
               << base::JoinString(report->stack, "\n");
    const auto outcome = report->outcome;
    const bool kept = RecordProblem(std::move(*report));
    if (outcome == ProblemOutcome::kBrowserClosed) {
      return;
    }
    // A window without its interface needs the restart even when the user has
    // muted the problem or already heard of another one.
    const bool closed = outcome == ProblemOutcome::kInterfaceClosed;
    if (kept || closed) {
      auto& owner = *static_cast<BrowserAdapter*>(self);
      std::ignore = owner.session_.Defer(
          base::BindOnce(&BrowserAdapter::ShowProblem,
                         owner.weak_factory_.GetWeakPtr(), closed));
    }
  };
  host.request_tabs = [](void* self) noexcept {
    auto& owner = *static_cast<BrowserAdapter*>(self);
    if (!owner.resending_tabs_) {
      owner.resending_tabs_ = owner.session_.Defer(base::BindOnce(
          &BrowserAdapter::ResendTabs, owner.weak_factory_.GetWeakPtr()));
    }
  };
}

void BrowserAdapter::ShowProblem(bool interface_closed) {
  if (closed_) {
    return;
  }
  if (interface_closed) {
    dialogs_->InterfaceClosed();
    if (find_bar_) {
      find_bar_->InterfaceClosed();
    }
  }
  // A Space of another profile is a child window without a frame of its own.
  if (hosted_ && frame_) {
    frame_->ShowProblem(interface_closed);
    return;
  }
  if (!browser_initialized_) {
    startup_problem_ = interface_closed || startup_problem_.value_or(false);
    return;
  }
  if (GetLiveWindow()) {
    ShowProblemAlert(*browser_, interface_closed);
  }
}

}  // namespace krypton_ui
