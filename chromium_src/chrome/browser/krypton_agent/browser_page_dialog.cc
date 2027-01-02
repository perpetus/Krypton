#include "chrome/browser/krypton_agent/browser_page_dialog.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/supports_user_data.h"
#include "base/task/bind_post_task.h"
#include "base/timer/timer.h"
#include "base/unguessable_token.h"
#include "chrome/browser/krypton_agent/browser_prompt_gate.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"

namespace krypton_agent {
namespace {

constexpr int kPendingDialog = 0;

using Reply = base::OnceCallback<void(bool, const std::u16string&)>;

class PendingDialog final : public base::SupportsUserData::Data {
 public:
  PendingDialog(content::RenderFrameHost& frame,
                std::string_view kind,
                std::u16string_view message,
                Reply reply)
      : document(frame.GetWeakDocumentPtr()),
        contents(
            content::WebContents::FromRenderFrameHost(&frame)->GetWeakPtr()),
        value({base::UnguessableToken::Create().ToString(), std::string(kind),
               base::UTF16ToUTF8(message.substr(0, 1024))}),
        reply(base::BindPostTaskToCurrentDefault(std::move(reply))) {
    expiry.Start(
        FROM_HERE, base::Seconds(45),
        base::BindOnce(&PendingDialog::Expire, base::Unretained(this)));
  }

  ~PendingDialog() override {
    if (reply) {
      std::move(reply).Run(false, {});
    }
  }

  void Expire() {
    if (contents) {
      DismissAgentPageDialog(*contents);
    }
  }

  const content::WeakDocumentPtr document;
  const base::WeakPtr<content::WebContents> contents;
  const BrowserPageDialog value;
  Reply reply;
  base::OneShotTimer expiry;
};

PendingDialog* Current(content::WebContents& contents) {
  auto* dialog =
      static_cast<PendingDialog*>(contents.GetUserData(&kPendingDialog));
  return dialog && dialog->document.AsRenderFrameHostIfValid() ==
                       contents.GetPrimaryMainFrame()
             ? dialog
             : nullptr;
}

}  // namespace

bool HoldAgentPageDialog(content::RenderFrameHost& frame,
                         std::string_view kind,
                         std::u16string_view message,
                         Reply& reply) {
  auto* contents = content::WebContents::FromRenderFrameHost(&frame);
  if (!contents || &frame != contents->GetPrimaryMainFrame() ||
      contents->GetUserData(&kPendingDialog) ||
      !NotifyAgentOfPageDialog(*contents)) {
    return false;
  }
  contents->SetUserData(
      &kPendingDialog,
      std::make_unique<PendingDialog>(frame, kind, message, std::move(reply)));
  return true;
}

std::optional<BrowserPageDialog> ReadAgentPageDialog(
    content::WebContents& contents) {
  auto* dialog = Current(contents);
  return dialog ? std::make_optional(dialog->value) : std::nullopt;
}

bool AnswerAgentPageDialog(content::WebContents& contents,
                           std::string_view id,
                           bool accept,
                           const std::u16string& prompt) {
  auto* dialog = Current(contents);
  if (!dialog || dialog->value.id != id ||
      (!prompt.empty() && dialog->value.kind != "prompt")) {
    return false;
  }
  auto reply = std::move(dialog->reply);
  DismissAgentPageDialog(contents);
  std::move(reply).Run(accept, prompt);
  return true;
}

void DismissAgentPageDialog(content::WebContents& contents) {
  contents.RemoveUserData(&kPendingDialog);
}

}  // namespace krypton_agent
