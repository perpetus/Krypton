// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/search_engine_list.h"

#include <string_view>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "ui/base/models/image_model.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {

KrStr Borrow(std::string_view value) {
  return {value.data(), value.size()};
}

KrSearchEngineId Id(const TemplateURL& engine) {
  return engine.id().value() > 0
             ? static_cast<KrSearchEngineId>(engine.id().value())
             : 0;
}

}  // namespace

SearchEngineList::SearchEngineList(
    Profile& profile,
    WindowSession& session,
    Images images,
    base::RepeatingCallback<void(KrImageId)> release_image,
    base::RepeatingClosure changed,
    base::RepeatingClosure default_changed)
    : profile_(profile),
      session_(session),
      images_(std::move(images)),
      release_image_(std::move(release_image)),
      changed_(std::move(changed)),
      default_changed_(std::move(default_changed)),
      icons_(profile,
             base::BindRepeating(&SearchEngineList::Publish,
                                 base::Unretained(this))) {}

SearchEngineList::~SearchEngineList() {
  for (const auto& [id, engine] : engines_) {
    if (engine.icon) {
      release_image_.Run(engine.icon);
    }
  }
}

void SearchEngineList::Show(bool shown) {
  if (shown == (service_ != nullptr)) {
    return;
  }
  if (!shown) {
    observation_.Reset();
    service_ = nullptr;
    icons_.Clear();
    return;
  }
  service_ = TemplateURLServiceFactory::GetForProfile(&*profile_);
  if (!service_) {
    return;
  }
  observation_.Observe(service_.get());
  service_->Load();
  Publish();
}

bool SearchEngineList::ready() const {
  return service_ && service_->loaded() && !engines_.empty();
}

bool SearchEngineList::managed() const {
  return service_ && !service_->CanDefaultSearchProviderBeModifiedByUser();
}

KrResult SearchEngineList::Choose(KrSearchEngineId id) {
  if (!ready() || !engines_.contains(id) || managed()) {
    return KR_ERR_INVALID_ARGUMENT;
  }
  return session_->Defer(
             base::BindOnce(&SearchEngineList::Apply, weak_.GetWeakPtr(), id))
             ? KR_OK
             : KR_ERR_UNSUPPORTED;
}

void SearchEngineList::Apply(KrSearchEngineId id) {
  if (!ready()) {
    return;
  }
  for (const auto& stored : service_->GetTemplateURLs()) {
    if (Id(*stored) == id && service_->CanMakeDefault(stored.get())) {
      service_->SetUserSelectedDefaultSearchProvider(stored.get());
      break;
    }
  }
  // Also when nothing changed, so that a pending choice ends.
  OnTemplateURLServiceChanged();
}

void SearchEngineList::Publish() {
  const auto* api = session_->api();
  if (!service_ || !service_->loaded() || !api ||
      !KR_HAS_SLOT(api, KrShellUI, remove_search_engine) ||
      !api->upsert_search_engine || !api->remove_search_engine) {
    return;
  }
  const auto* current = service_->GetDefaultSearchProvider();
  const uint32_t managed_flag = managed() ? KR_SEARCH_ENGINE_MANAGED : 0;
  base::flat_map<KrSearchEngineId, Engine> next;
  std::vector<KrImageId> unused;
  uint32_t order = 0;
  for (const auto& stored : service_->GetTemplateURLs()) {
    const TemplateURL& engine = *stored;
    const auto id = Id(engine);
    const bool is_default = &engine == current;
    if (!id || engine.bang_id() || engine.short_name().empty() ||
        (!is_default && !service_->CanMakeDefault(&engine))) {
      continue;
    }
    Engine value{
        .name = base::UTF16ToUTF8(engine.short_name()),
        .keyword = base::UTF16ToUTF8(engine.keyword()),
        .flags = managed_flag | (is_default ? KR_SEARCH_ENGINE_DEFAULT : 0u),
        .order = order++,
        .in_address_menu =
            service_->ShowInDefaultList(&engine) ||
            engine.is_active() == TemplateURLData::ActiveStatus::kTrue};
    const auto known = engines_.find(id);
    // An engine that became another one needs another icon.
    if (known != engines_.end() && known->second.icon) {
      if (known->second.keyword == value.keyword) {
        value.icon = known->second.icon;
      } else {
        unused.push_back(known->second.icon);
      }
    }
    if (!value.icon) {
      value.icon = FindIcon(engine, is_default);
    }
    if (known == engines_.end() || known->second != value) {
      const KrSearchEngine wire{sizeof(wire),       id,
                                value.flags,        value.order,
                                Borrow(value.name), Borrow(value.keyword),
                                value.icon,         value.in_address_menu};
      api->upsert_search_engine(api->self, &wire);
    }
    next.emplace(id, std::move(value));
  }
  for (const auto& [id, engine] : engines_) {
    if (!next.contains(id)) {
      api->remove_search_engine(api->self, id);
      if (engine.icon) {
        unused.push_back(engine.icon);
      }
    }
  }
  engines_ = std::move(next);
  for (const auto icon : unused) {
    release_image_.Run(icon);
  }
  const auto previous = std::exchange(default_, current ? Id(*current) : 0);
  if (previous && previous != default_) {
    default_changed_.Run();
  }
}

KrImageId SearchEngineList::FindIcon(const TemplateURL& engine,
                                     bool is_default) {
  if (engine.prepopulate_id() || !images_) {
    return 0;
  }
  const GURL address = engine.GenerateSearchURL(service_->search_terms_data());
  const auto icon = is_default ? icons_.Fetch(address, engine.favicon_url())
                               : icons_.Find(address);
  return icon.IsEmpty() ? 0 : images_.Run(icon).value_or(0);
}

void SearchEngineList::OnTemplateURLServiceChanged() {
  Publish();
  changed_.Run();
}

void SearchEngineList::OnTemplateURLServiceShuttingDown() {
  observation_.Reset();
  service_ = nullptr;
  changed_.Run();
}

}  // namespace krypton_ui
