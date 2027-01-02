// Copyright 2027 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_PLUGINS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_PLUGINS_H_

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "krypton_ui/abi/core/types.h"

class Profile;
struct KrPluginDraftReport;

namespace ui {
class Accelerator;
}

namespace krypton_ui {

class WindowSession;

// The plugins of one window's interface: where the profile keeps them, and
// those that the assistant writes for the user. The interface checks and runs
// them, and asks the user about each.
class BrowserPlugins {
 public:
  // What came of a plugin, in words for the assistant.
  using Answer = base::OnceCallback<void(std::string text, bool failed)>;

  BrowserPlugins(Profile& profile, WindowSession& session);
  ~BrowserPlugins();
  BrowserPlugins(const BrowserPlugins&) = delete;
  BrowserPlugins& operator=(const BrowserPlugins&) = delete;

  // None run in private and guest windows, which get an empty path.
  KrStr folder() const;
  void OpenFolder();

  // Whether the assistant can write one here.
  bool can_write() const;
  // What a plugin may hold and the IDs of those that the assistant wrote, or
  // with an ID that plugin itself.
  std::string Describe(std::string_view id) const;
  // Answers after the user decided, or when the plugin has mistakes.
  void Write(const std::string& manifest, Answer answer);
  void Report(const KrPluginDraftReport* report);

  // A key that neither the page nor the browser used. Returns whether a plugin
  // has it as its shortcut.
  bool HandleKey(const ui::Accelerator& key);

 private:
  void Finish(uint64_t id, std::string text, bool failed);

  const raw_ref<Profile> profile_;
  const raw_ref<WindowSession> session_;
  const std::string folder_;
  uint64_t last_id_ = 0;
  std::map<uint64_t, Answer> waiting_;
  base::WeakPtrFactory<BrowserPlugins> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_PLUGINS_H_
