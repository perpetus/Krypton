// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SEARCH_ENGINE_LIST_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SEARCH_ENGINE_LIST_H_

#include <cstdint>
#include <string>

#include "base/containers/flat_map.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/types/expected.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi.h"
#include "chrome/browser/ui/krypton_ui/site_icons.h"
#include "components/search_engines/template_url_service_observer.h"

class Profile;
class TemplateURL;
class TemplateURLService;
namespace ui {
class ImageModel;
}

namespace krypton_ui {
class WindowSession;

// The search engines that can become the default one. The interface offers them
// in Settings, at the first start and in the address field, and hears about
// them only while one of those is open.
class SearchEngineList final : public TemplateURLServiceObserver {
 public:
  using Images = base::RepeatingCallback<base::expected<KrImageId, std::string>(
      const ui::ImageModel&)>;
  // `changed` runs after every change, `default_changed` after another engine
  // became the default one.
  SearchEngineList(Profile& profile,
                   WindowSession& session,
                   Images images,
                   base::RepeatingCallback<void(KrImageId)> release_image,
                   base::RepeatingClosure changed,
                   base::RepeatingClosure default_changed);
  ~SearchEngineList() override;
  SearchEngineList(const SearchEngineList&) = delete;
  SearchEngineList& operator=(const SearchEngineList&) = delete;

  void Show(bool shown);
  bool ready() const;
  // Whether policy decides the default engine.
  bool managed() const;
  KrResult Choose(KrSearchEngineId id);

 private:
  struct Engine {
    std::string name, keyword;
    uint32_t flags = 0, order = 0;
    KrImageId icon = 0;
    bool in_address_menu = false;
    bool operator==(const Engine&) const = default;
  };

  void Publish();
  void Apply(KrSearchEngineId id);
  // 0 for a built-in engine, which the interface has artwork for.
  KrImageId FindIcon(const TemplateURL& engine, bool is_default);
  void OnTemplateURLServiceChanged() override;
  void OnTemplateURLServiceShuttingDown() override;

  const raw_ref<Profile> profile_;
  const raw_ref<WindowSession> session_;
  const Images images_;
  const base::RepeatingCallback<void(KrImageId)> release_image_;
  const base::RepeatingClosure changed_;
  const base::RepeatingClosure default_changed_;
  SiteIcons icons_;
  // Set while shown.
  raw_ptr<TemplateURLService> service_ = nullptr;
  base::ScopedObservation<TemplateURLService, TemplateURLServiceObserver>
      observation_{this};
  // What the interface knows. It keeps the engines while they aren't shown.
  base::flat_map<KrSearchEngineId, Engine> engines_;
  KrSearchEngineId default_ = 0;
  base::WeakPtrFactory<SearchEngineList> weak_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SEARCH_ENGINE_LIST_H_
