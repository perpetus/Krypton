// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/problem_dialogs.h"

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/lifetime/application_lifetime.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/dialogs/browser_dialogs.h"
#include "chrome/browser/ui/krypton_ui/browser_dialogs.h"
#include "chrome/browser/ui/krypton_ui/problem_report.h"
#include "chrome/browser/ui/krypton_ui/problem_store.h"
#include "chrome/browser/ui/singleton_tabs.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/color/color_id.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {

constexpr int kIconSize = 32;

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kMuteId);

// Runs once the current dialog is gone.
void Post(base::OnceClosure task) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                           std::move(task));
}

bool HasWindow(const base::WeakPtr<BrowserWindowInterface>& browser) {
  return browser && !browser->IsDeleteScheduled() && browser->GetWindow();
}

void OfferDumps(base::WeakPtr<BrowserWindowInterface> browser,
                CrashDumpOffer offer_dumps) {
  if (HasWindow(browser)) {
    offer_dumps(browser.get());
  }
}

class IssueDialogDelegate final : public ui::DialogModelDelegate {
 public:
  IssueDialogDelegate(base::WeakPtr<BrowserWindowInterface> browser,
                      std::unique_ptr<ProblemReport> report)
      : browser_(std::move(browser)), report_(std::move(report)) {}

  void OnReport() {
    OnDismissed();
    if (HasWindow(browser_)) {
      ShowSingletonTab(browser_.get(), ProblemIssueUrl(std::move(*report_)));
    }
  }

  void OnDismissed() {
    if (dialog_model()->GetCheckboxByUniqueId(kMuteId)->is_checked()) {
      MuteProblem(report_->location);
    }
  }

 private:
  const base::WeakPtr<BrowserWindowInterface> browser_;
  const std::unique_ptr<ProblemReport> report_;
};

void OfferIssue(base::WeakPtr<BrowserWindowInterface> browser,
                std::unique_ptr<ProblemReport> report,
                CrashDumpOffer offer_dumps) {
  auto owned =
      std::make_unique<IssueDialogDelegate>(browser, std::move(report));
  auto* delegate = owned.get();
  chrome::ShowBrowserModal(
      browser.get(),
      ui::DialogModel::Builder(std::move(owned))
          .SetTitle(u"Report the crash on GitHub?")
          .SetIcon(ui::ImageModel::FromVectorIcon(kSadTabIcon, ui::kColorIcon,
                                                  kIconSize))
          .AddParagraph(ui::DialogModelLabel(
              u"Krypton\u2019s interface crashed the last time you used it. "
              u"An issue on GitHub helps us find out why and fix it."))
          .AddParagraph(ui::DialogModelLabel(
              u"The issue is already filled in with your Krypton and system "
              u"versions, your graphics card and what failed. It leaves out "
              u"your pages and what you typed. You can read it before you "
              u"submit it with your GitHub account."))
          .AddCheckbox(kMuteId, ui::DialogModelLabel(
                                    u"Don\u2019t show this again for this "
                                    u"problem"))
          .AddOkButton(
              base::BindOnce(&IssueDialogDelegate::OnReport,
                             base::Unretained(delegate)),
              ui::DialogModel::Button::Params().SetLabel(u"Report on GitHub"))
          .AddCancelButton(
              base::BindOnce(&IssueDialogDelegate::OnDismissed,
                             base::Unretained(delegate)),
              ui::DialogModel::Button::Params().SetLabel(u"No thanks"))
          // It appears on its own, so a stray Enter mustn't open a page.
          .OverrideDefaultButton(ui::mojom::DialogButton::kNone)
          .OverrideShowCloseButton(/*show_close_button=*/true)
          .SetCloseActionCallback(base::BindOnce(
              &IssueDialogDelegate::OnDismissed, base::Unretained(delegate)))
          .SetDialogDestroyingCallback(base::BindOnce(
              &Post, base::BindOnce(&OfferDumps, browser, offer_dumps)))
          .Build());
}

void OnProblemTaken(base::WeakPtr<BrowserWindowInterface> browser,
                    bool crashed,
                    CrashDumpOffer offer_dumps,
                    std::unique_ptr<ProblemReport> report) {
  if (!HasWindow(browser)) {
    return;
  }
  if (report && !IsProblemMuted(report->location)) {
    OfferIssue(std::move(browser), std::move(report), offer_dumps);
  } else if (crashed) {
    OfferDumps(std::move(browser), offer_dumps);
  }
}

}  // namespace

void ShowProblemAlert(BrowserWindowInterface& browser, bool interface_closed) {
  // The interface is what just failed.
  const auto keep_in_browser = BrowserDialogs::KeepInBrowser();
  chrome::ShowBrowserModal(
      &browser,
      ui::DialogModel::Builder()
          .SetTitle(u"Krypton\u2019s interface crashed")
          .SetIcon(ui::ImageModel::FromVectorIcon(kSadTabIcon, ui::kColorIcon,
                                                  kIconSize))
          .AddParagraph(ui::DialogModelLabel(
              interface_closed
                  ? u"This window has lost its tabs and buttons. Restart "
                    u"Krypton to bring them back."
                  : u"Krypton is still running, but it may not work as it "
                    u"should. Restart it to fix that."))
          .AddParagraph(ui::DialogModelLabel(
              u"Your tabs open again afterwards, except the ones in Incognito "
              u"windows. You can then report what happened."))
          .AddOkButton(
              base::BindOnce(&Post, base::BindOnce(&chrome::AttemptRestart)),
              ui::DialogModel::Button::Params().SetLabel(u"Restart Krypton"))
          .AddCancelButton(base::DoNothing(),
                           ui::DialogModel::Button::Params().SetLabel(u"Later"))
          .OverrideDefaultButton(ui::mojom::DialogButton::kNone)
          .OverrideShowCloseButton(/*show_close_button=*/true)
          .Build());
}

void ShowLastRunReports(BrowserWindowInterface& browser,
                        bool crashed,
                        CrashDumpOffer offer_dumps) {
  static bool shown = false;
  if (std::exchange(shown, true)) {
    // Another profile's first window can still have dumps to offer.
    if (crashed) {
      OfferDumps(browser.GetWeakPtr(), offer_dumps);
    }
    return;
  }
  TakeRecordedProblem(base::BindOnce(&OnProblemTaken, browser.GetWeakPtr(),
                                     crashed, offer_dumps));
}

}  // namespace krypton_ui
