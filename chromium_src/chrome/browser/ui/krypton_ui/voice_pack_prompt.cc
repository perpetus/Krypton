// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/voice_pack_prompt.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ref.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/krypton_speech/model_manifest.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/dialogs/browser_dialogs.h"
#include "chrome/browser/ui/krypton_ui/dictation_controller.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/models/combobox_model.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"

namespace krypton_ui {
namespace {

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kPackId);

// Every pack by language, the smaller ones first.
class PackChoices final : public ui::ComboboxModel {
 public:
  explicit PackChoices(const krypton_voice::ModelPack* suggested) {
    for (const auto& pack : krypton_voice::kPacks) {
      choices_.push_back({VoiceLanguageName(pack.language), &pack});
    }
    std::ranges::sort(choices_, {}, [](const Choice& choice) {
      return std::tuple(std::u16string_view(choice.language),
                        choice.pack->download_size);
    });
    for (size_t index = 0; index < choices_.size(); ++index) {
      if (choices_[index].pack == suggested) {
        suggested_ = index;
      }
    }
  }

  const krypton_voice::ModelPack& pack(size_t index) const {
    return *choices_[index].pack;
  }

  // ui::ComboboxModel:
  size_t GetItemCount() const override { return choices_.size(); }
  std::u16string GetItemAt(size_t index) const override {
    const auto& [language, pack] = choices_[index];
    const std::u16string size =
        base::NumberToString16((pack->download_size + 500'000) / 1'000'000);
    // Only a language with several packs has something to compare.
    const auto count =
        std::ranges::count(choices_, language, &Choice::language);
    const std::u16string_view quality = count == 1          ? u""
                                        : pack->lightweight ? u"smallest, "
                                        : pack->id.ends_with("-medium")
                                            ? u"most accurate, "
                                        : count == 2 ? u"more accurate, "
                                                     : u"balanced, ";
    return base::StrCat({language, u" (", quality, size, u" MB)"});
  }
  std::optional<size_t> GetDefaultIndex() const override { return suggested_; }

 private:
  struct Choice {
    std::u16string language;
    const krypton_voice::ModelPack* pack;
  };
  std::vector<Choice> choices_;
  size_t suggested_ = 0;
};

class PromptDelegate final : public ui::DialogModelDelegate {
 public:
  PromptDelegate(const PackChoices& choices,
                 base::OnceCallback<void(std::string)> download)
      : choices_(choices), download_(std::move(download)) {}

  void OnAccepted() {
    const auto index =
        dialog_model()->GetComboboxByUniqueId(kPackId)->selected_index();
    std::move(download_).Run(std::string(choices_->pack(index).id));
  }

 private:
  // The dialog's combobox owns it.
  const raw_ref<const PackChoices> choices_;
  base::OnceCallback<void(std::string)> download_;
};

}  // namespace

void ShowVoicePackPrompt(BrowserWindowInterface& browser,
                         const krypton_voice::ModelPack* suggested,
                         base::OnceCallback<void(std::string id)> download) {
  auto choices = std::make_unique<PackChoices>(suggested);
  auto owned = std::make_unique<PromptDelegate>(*choices, std::move(download));
  auto* delegate = owned.get();
  chrome::ShowBrowserModal(
      &browser,
      ui::DialogModel::Builder(std::move(owned))
          .SetTitle(u"Voice typing needs a voice pack")
          .AddParagraph(ui::DialogModelLabel(
              u"Krypton turns your speech into text on this computer, so your "
              u"voice never leaves it. Choose the language you speak to "
              u"download its voice pack."))
          .AddCombobox(kPackId, u"Language", std::move(choices))
          .AddOkButton(base::BindOnce(&PromptDelegate::OnAccepted,
                                      base::Unretained(delegate)),
                       ui::DialogModel::Button::Params().SetLabel(u"Download"))
          .AddCancelButton(
              base::DoNothing(),
              ui::DialogModel::Button::Params().SetLabel(u"Not now"))
          .OverrideShowCloseButton(/*show_close_button=*/true)
          .Build());
}

}  // namespace krypton_ui
