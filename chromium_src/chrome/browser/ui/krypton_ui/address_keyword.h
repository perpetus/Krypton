// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_ADDRESS_KEYWORD_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_ADDRESS_KEYWORD_H_

#include <optional>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/types/expected.h"
#include "krypton_ui/abi/core/types.h"

class OmniboxController;
struct AutocompleteMatch;
namespace ui {
class ImageModel;
}

namespace krypton_ui {
class SiteIcons;

// The site that the address field searches instead of the default engine, such
// as Wikipedia after "!w". Holds the name and the icon that the interface
// shows in place of the keyword.
class AddressKeyword {
 public:
  using Images = base::RepeatingCallback<base::expected<KrImageId, std::string>(
      const ui::ImageModel&)>;
  AddressKeyword(SiteIcons& icons,
                 Images images,
                 base::RepeatingCallback<void(KrImageId)> release_image);
  ~AddressKeyword();
  AddressKeyword(const AddressKeyword&) = delete;
  AddressKeyword& operator=(const AddressKeyword&) = delete;

  // Follows the keyword that the edit model uses. Returns whether the name or
  // the icon changed. Icons can arrive later, so follow again then.
  bool Follow(OmniboxController& controller);
  void Clear();

  const std::string& name() const { return name_; }
  KrImageId icon() const { return icon_; }

 private:
  const raw_ref<SiteIcons> icons_;
  const Images images_;
  const base::RepeatingCallback<void(KrImageId)> release_image_;
  std::u16string keyword_;
  std::string name_;
  KrImageId icon_ = 0;
};

// Where Enter leads when `words` were typed in a field that searches the site
// of a keyword, or when `words` themselves name a bang ("!w cats", "cats !w").
// A keyword without words leads to the site itself. Empty for anything else.
std::optional<AutocompleteMatch> KeywordDestination(
    OmniboxController& controller,
    const std::u16string& words,
    bool in_keyword);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_ADDRESS_KEYWORD_H_
