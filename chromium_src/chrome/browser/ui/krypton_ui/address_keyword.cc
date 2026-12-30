// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/address_keyword.h"

#include <utility>

#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/krypton_ui/bang_suggestions.h"
#include "chrome/browser/ui/krypton_ui/site_icons.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/omnibox/omnibox_edit_model.h"
#include "components/omnibox/browser/autocomplete_classifier.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/omnibox_client.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/image/image.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {

// An address on the site, for its home page and its icon.
GURL SearchAddress(const TemplateURL& engine,
                   const TemplateURLService& engines) {
  const GURL url = engine.GenerateSearchURL(engines.search_terms_data());
  return url.SchemeIsHTTPOrHTTPS() ? url : GURL();
}

}  // namespace

AddressKeyword::AddressKeyword(
    SiteIcons& icons,
    Images images,
    base::RepeatingCallback<void(KrImageId)> release_image)
    : icons_(icons),
      images_(std::move(images)),
      release_image_(std::move(release_image)) {}

AddressKeyword::~AddressKeyword() {
  Clear();
}

bool AddressKeyword::Follow(OmniboxController& controller) {
  const auto* model = controller.edit_model();
  const std::u16string keyword =
      model->is_keyword_selected() ? model->keyword() : std::u16string();
  const bool other = keyword != keyword_;
  if (other) {
    Clear();
    keyword_ = keyword;
  }
  if (keyword_.empty() || icon_) {
    return other;
  }
  const auto& engines = *controller.client()->GetTemplateURLService();
  const TemplateURL* engine = engines.GetTemplateURLForKeyword(keyword_);
  if (!engine) {
    return other;
  }
  name_ = base::UTF16ToUTF8(engine->short_name());
  const auto icon = engine->type() == TemplateURL::OMNIBOX_API_EXTENSION
                        ? ui::ImageModel::FromImage(
                              controller.client()->GetExtensionIcon(engine))
                        : icons_->Fetch(SearchAddress(*engine, engines),
                                        engine->favicon_url());
  if (icon.IsEmpty() || !images_) {
    return other;
  }
  icon_ = images_.Run(icon).value_or(0);
  return other || icon_;
}

void AddressKeyword::Clear() {
  if (icon_ && release_image_) {
    release_image_.Run(icon_);
  }
  icon_ = 0;
  keyword_.clear();
  name_.clear();
}

std::optional<AutocompleteMatch> KeywordDestination(
    OmniboxController& controller,
    const std::u16string& words,
    bool in_keyword) {
  auto* model = controller.edit_model();
  std::u16string keyword;
  std::u16string rest;
  if (in_keyword) {
    keyword = model->keyword();
    rest = base::TrimWhitespace(words, base::TRIM_ALL);
  } else if (auto bang = FindBang(words)) {
    keyword = std::move(bang->keyword);
    rest = std::move(bang->words);
  }
  if (keyword.empty()) {
    return std::nullopt;
  }
  const auto& engines = *controller.client()->GetTemplateURLService();
  const TemplateURL* engine = engines.GetTemplateURLForKeyword(keyword);
  if (!engine || !engine->CanBeUsedForKeywordMatching()) {
    return std::nullopt;
  }

  AutocompleteMatch match;
  if (rest.empty() && engine->type() != TemplateURL::OMNIBOX_API_EXTENSION) {
    const GURL address = SearchAddress(*engine, engines);
    if (!address.is_valid()) {
      return std::nullopt;
    }
    controller.client()->GetAutocompleteClassifier()->Classify(
        base::UTF8ToUTF16(address.GetWithEmptyPath().spec()),
        /*in_keyword_mode=*/false,
        /*allow_exact_keyword_match=*/false, model->GetPageClassification(),
        &match, nullptr);
  } else {
    controller.client()->GetAutocompleteClassifier()->Classify(
        base::StrCat({keyword, u" ", rest}), /*in_keyword_mode=*/true,
        /*allow_exact_keyword_match=*/true, model->GetPageClassification(),
        &match, nullptr);
  }
  return match.destination_url.is_valid() ? std::optional(std::move(match))
                                          : std::nullopt;
}

}  // namespace krypton_ui
