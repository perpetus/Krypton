// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/agent_sites.h"

#include <string>
#include <utility>

#include "chrome/browser/krypton_agent/site_allowlist.h"
#include "chrome/browser/profiles/profile.h"
#include "krypton_ui/abi/agent.h"
#include "krypton_ui/abi/ui.h"

namespace krypton_ui {

using records::Flag;
using records::IsSet;
using records::Text;
using records::ToKr;

namespace {

constexpr size_t kMaxEntryBytes = 512;

}  // namespace

AgentSites::AgentSites(Profile& profile, AgentUi& ui)
    : profile_(profile), ui_(ui) {}

AgentSites::~AgentSites() = default;

void AgentSites::Publish() {
  const auto* ui = ui_->chat();
  if (!ui) {
    return;
  }
  AgentRecords next;
  auto allowlist = krypton_agent::GetAgentSiteAllowlist(*profile_);
  for (auto& site : *allowlist.FindList("entries")) {
    if (site.is_dict()) {
      const auto id = ids_.For(Text(site.GetDict(), "entry"));
      next.insert_or_assign(id, std::move(site).TakeDict());
    }
  }
  records::Reconcile(
      sites_, std::move(next),
      [ui](KrAgentRecordId id, const base::DictValue& site) {
        if (KR_HAS_SLOT(ui, KrShellUI, upsert_agent_site) &&
            ui->upsert_agent_site) {
          const KrAgentSite row{.struct_size = sizeof(KrAgentSite),
                                .id = id,
                                .flags = Flag(IsSet(site, "user_content"),
                                              KR_AGENT_SITE_USER_CONTENT),
                                .origin = ToKr(Text(site, "entry"))};
          ui->upsert_agent_site(ui->self, &row);
        }
      },
      [ui](KrAgentRecordId id) {
        if (KR_HAS_SLOT(ui, KrShellUI, remove_agent_site) &&
            ui->remove_agent_site) {
          ui->remove_agent_site(ui->self, id);
        }
      });
}

bool AgentSites::Add(KrStr entry, uint32_t flags) {
  return krypton_agent::SetAgentSiteAllowlistEntry(
      *profile_, Text(entry), /*allowed=*/true,
      /*acknowledged_user_content=*/(flags & KR_AGENT_SITE_USER_CONTENT) != 0);
}

bool AgentSites::Remove(KrAgentRecordId id) {
  const auto* site = records::Find(sites_, id);
  // The list changes while the entry goes, so it can't be the argument.
  const std::string entry(site ? Text(*site, "entry") : std::string_view());
  return site && krypton_agent::SetAgentSiteAllowlistEntry(
                     *profile_, entry, /*allowed=*/false,
                     /*acknowledged_user_content=*/false);
}

uint32_t AgentSites::Flags(KrStr entry) const {
  if (!records::Fits(entry, kMaxEntryBytes)) {
    return 0;
  }
  const auto status =
      krypton_agent::GetAgentSiteEntryStatus(*profile_, Text(entry));
  return Flag(status.valid, KR_AGENT_SITE_VALID) |
         Flag(status.user_content, KR_AGENT_SITE_USER_CONTENT);
}

}  // namespace krypton_ui
