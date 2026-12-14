// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_H_

#include <memory>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/weak_ptr.h"
#include "base/supports_user_data.h"
#include "base/time/time.h"

class BrowserWindowInterface;
class Profile;
namespace sessions::tab_restore {
struct Tab;
}

namespace krypton_ui {

class BrowserAdapter;
struct ArchivedTabSummary;

class TabArchive final : public base::SupportsUserData::Data {
 public:
  static TabArchive* ForProfile(Profile& profile);
  ~TabArchive() override;

  void AddWindow(BrowserAdapter& adapter);
  void RemoveWindow(BrowserAdapter& adapter);
  void TabsChanged();
  base::CallbackListSubscription Observe(base::RepeatingClosure changed);
  const std::vector<ArchivedTabSummary>& entries() const;
  bool loading() const;
  void Remove(std::string id);
  void Reopen(std::string id,
              base::WeakPtr<BrowserWindowInterface> window,
              bool background);
  bool ReopenClosedTabInBackground(const sessions::tab_restore::Tab& tab,
                                   BrowserWindowInterface& window);
  void Clear(base::Time begin,
             base::Time end,
             base::OnceCallback<void(bool)> done);

 private:
  class Impl;
  explicit TabArchive(Profile& profile);
  std::unique_ptr<Impl> impl_;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_TAB_ARCHIVE_H_
