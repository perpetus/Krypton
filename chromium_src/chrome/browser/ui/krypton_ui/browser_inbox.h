// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_INBOX_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_INBOX_H_

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/krypton_ui/inbox_previews.h"
#include "krypton_ui/abi/core/types.h"

class GURL;
struct KrBrowser;
namespace tabs {
class TabInterface;
}

namespace krypton_ui {

class BrowserAdapter;

// Marks this window's inbox tabs, answers its hover previews and runs their
// commands. The profile's InboxPreviews service reads the mail.
class BrowserInbox final : public InboxPreviews::Client {
 public:
  // Null in windows that never show inbox previews, private ones included.
  static std::unique_ptr<BrowserInbox> Create(BrowserAdapter& owner);
  static void Bind(KrBrowser& host);

  explicit BrowserInbox(BrowserAdapter& owner);
  ~BrowserInbox() override;
  BrowserInbox(const BrowserInbox&) = delete;
  BrowserInbox& operator=(const BrowserInbox&) = delete;

  // `tab` was published; its address, pin or container may have changed.
  void TabPublished(tabs::TabInterface& tab);
  void TabRemoved(KrTabId tab);
  void WindowStateChanged();
  void StopPreview();

 private:
  struct Tab {
    InboxKey key;
    uint32_t flags = 0;  // As published.
    uint32_t unread = 0;
  };

  // InboxPreviews::Client:
  void OnInboxesChanged() override;
  bool IsInboxWindowVisible() const override;
  void CollectInboxes(std::set<InboxKey>& inboxes) const override;

  [[nodiscard]] std::optional<InboxKey> KeyFor(tabs::TabInterface& tab) const;
  [[nodiscard]] bool Offered() const;
  void Publish(KrTabId id, Tab& tab);

  KrResult RequestPreview(uint32_t request, KrTabId tab);
  void CancelPreview(uint32_t request);
  void StartPreview(uint32_t request, KrTabId tab);
  void SendPreview();

  KrResult Command(KrTabId tab, uint32_t command, KrStr argument);
  void RunCommand(KrTabId tab, uint32_t command, const std::string& argument);
  // Selects the tab, in its Space, and loads `url` there.
  void Open(KrTabId tab, const GURL& url);

  const raw_ref<BrowserAdapter> owner_;
  raw_ptr<InboxPreviews> service_ = nullptr;  // Set by the first inbox tab.
  std::map<KrTabId, Tab> tabs_;
  uint32_t preview_request_ = 0;
  KrTabId preview_tab_ = 0;
  base::WeakPtrFactory<BrowserInbox> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_INBOX_H_
