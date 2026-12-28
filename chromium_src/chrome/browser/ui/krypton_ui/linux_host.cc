// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/linux_host.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/ref_counted.h"
#include "base/strings/utf_string_conversions.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/clipboard_constants.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/linux/linux_ui.h"

namespace krypton_ui {

LinuxHost::LinuxHost(KrUiConnectLinuxFn connect) {
  if (!connect) {
    return;
  }
  const KrLinuxHost host{
      sizeof(KrLinuxHost), this, &LinuxHost::ClipboardRevision,
      &LinuxHost::ReadClipboardText, &LinuxHost::WriteClipboardText};
  module_.struct_size = sizeof(module_);
  if (const KrResult result = connect(&host, &module_); result != KR_OK) {
    LOG(ERROR) << "KryptonUI doesn't use the browser's clipboard (error "
               << static_cast<unsigned>(result) << ").";
    module_ = {};
    return;
  }
  if (module_.set_reduced_motion) {
    // `this` owns the subscription.
    animations_subscription_ =
        ui::LinuxUi::RegisterAnimationsEnabledCallback(base::BindRepeating(
            &LinuxHost::PassReducedMotion, base::Unretained(this)));
    PassReducedMotion();
  }
}

LinuxHost::~LinuxHost() = default;

// static
uint64_t LinuxHost::ClipboardRevision(void* self) {
  auto& host = *static_cast<LinuxHost*>(self);
  DCHECK_CALLED_ON_VALID_SEQUENCE(host.sequence_checker_);
  auto* clipboard = ui::Clipboard::GetForCurrentThread();
  if (const auto& current =
          clipboard->GetSequenceNumber(ui::ClipboardBuffer::kCopyPaste);
      host.clipboard_ != current) {
    host.clipboard_ = current;
    ++host.clipboard_revision_;
  }
  // The window system names the formats along with the change, so the answer
  // comes at once. Should it ever not, there may be text.
  auto has_text = base::MakeRefCounted<base::RefCountedData<bool>>(true);
  clipboard->GetStandardFormats(
      ui::ClipboardBuffer::kCopyPaste, /*data_dst=*/std::nullopt,
      base::BindOnce(
          [](scoped_refptr<base::RefCountedData<bool>> has_text,
             std::vector<std::u16string> formats) {
            has_text->data = std::ranges::contains(
                formats, std::u16string(ui::kMimeTypePlainText16));
          },
          has_text));
  return has_text->data ? host.clipboard_revision_ : 0;
}

// static
void LinuxHost::ReadClipboardText(void* self,
                                  KrLinuxTextFn receive,
                                  void* context) {
  auto& host = *static_cast<LinuxHost*>(self);
  DCHECK_CALLED_ON_VALID_SEQUENCE(host.sequence_checker_);
  ui::Clipboard::GetForCurrentThread()->ReadText(
      ui::ClipboardBuffer::kCopyPaste, /*data_dst=*/std::nullopt,
      base::BindOnce(&LinuxHost::PassText, host.weak_factory_.GetWeakPtr(),
                     receive, context));
}

// static
void LinuxHost::WriteClipboardText(void* self, KrStr text) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(
      static_cast<LinuxHost*>(self)->sequence_checker_);
  ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
      .WriteText(base::UTF8ToUTF16(std::string_view(text.data, text.size)));
}

void LinuxHost::PassText(KrLinuxTextFn receive,
                         void* context,
                         std::u16string text) {
  const std::string value = base::UTF16ToUTF8(text);
  receive(context, value.empty() ? KrStr{} : KrStr{value.data(), value.size()});
}

void LinuxHost::PassReducedMotion() {
  const auto* linux_ui = ui::LinuxUi::instance();
  module_.set_reduced_motion(linux_ui && !linux_ui->AnimationsEnabled());
}

}  // namespace krypton_ui
