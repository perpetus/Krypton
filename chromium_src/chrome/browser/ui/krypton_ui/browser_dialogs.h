// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_DIALOGS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_DIALOGS_H_

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "base/auto_reset.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/krypton_ui/dialog_record.h"
#include "chrome/browser/ui/krypton_ui/dialog_style.h"
#include "krypton_ui/abi/core/types.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/native_ui_types.h"

struct KrBrowser;

namespace views {
class BubbleDialogModelHost;
class Widget;
}  // namespace views

namespace krypton_ui {

class BrowserAdapter;

// The dialogs that this window's interface draws for the browser. Each keeps
// its Chromium window, hidden, so the code that opened it doesn't know.
class BrowserDialogs {
 public:
  // The Chromium side of one of them.
  class Dialog {
   public:
    // May destroy the dialog.
    virtual void OnDialogAction(const DialogAction& action) = 0;
    // The interface can't show it, so its own window has to. The dialog has
    // already been removed.
    virtual void DrawInBrowser() = 0;
    // The browser window became the active one, or stopped being it.
    virtual void OnWindowActiveChanged(bool active) = 0;

   protected:
    virtual ~Dialog() = default;
  };

  // How a dialog looks besides what its model says.
  struct Presentation {
    uint32_t placement = 0;  // KrDialogPlacement
    gfx::Rect area;          // In the browser view.
    bool take_focus = false;
  };

  static void Bind(KrBrowser& host);
  // The dialogs of the browser window that directly holds `view`. Null when
  // its interface can't draw any.
  [[nodiscard]] static BrowserDialogs* For(gfx::NativeView view);
  // Gives the dialogs that the browser draws for the window around `view` the
  // look of its interface.
  static void ApplyStyle(gfx::NativeView view);
  // Dialogs opened while this lives are drawn by the browser.
  [[nodiscard]] static base::AutoReset<bool> KeepInBrowser();

  explicit BrowserDialogs(BrowserAdapter& owner);
  ~BrowserDialogs();
  BrowserDialogs(const BrowserDialogs&) = delete;
  BrowserDialogs& operator=(const BrowserDialogs&) = delete;

  [[nodiscard]] KrDialogId Add(Dialog& dialog);
  // Closes it in the interface too.
  void Remove(KrDialogId id);
  // Opens the dialog in the interface, or tells it what changed. Returns false
  // when the interface won't show it.
  [[nodiscard]] bool Show(KrDialogId id,
                          views::BubbleDialogModelHost& host,
                          const Presentation& presentation);

  // This window's look, as far as its interface has told, or else a plain light
  // or dark one.
  [[nodiscard]] DialogStyle style(bool dark) const;

  // Whether a dialog covers this window, which the interface then dims.
  [[nodiscard]] bool covers_window() const;
  // `screen` in the browser view, or the active page if it's empty. Empty while
  // the page has no size.
  [[nodiscard]] gfx::Rect PageArea(const gfx::Rect& screen) const;
  // Where to show a dialog about the control at `screen`, which can be hidden.
  [[nodiscard]] gfx::Rect AnchorArea(const gfx::Rect& screen) const;
  // Whether the user is in this window, so that a dialog may take the keyboard.
  [[nodiscard]] bool OwnsKeyboard() const;
  // Brings the window forward for a dialog about all of it.
  void PresentWindow();
  void WindowActiveChanged(bool active);
  // The interface is gone. Its dialogs move to windows of their own.
  void InterfaceClosed();

  [[nodiscard]] base::WeakPtr<BrowserDialogs> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  struct Entry {
    explicit Entry(Dialog& dialog);
    Entry(Entry&&);
    Entry& operator=(Entry&&);
    ~Entry();

    raw_ptr<Dialog> dialog;
    // What the interface shows. Empty until it has been told.
    std::optional<DialogRecord> shown;
    std::vector<KrImageId> images;
  };

  [[nodiscard]] static BrowserDialogs* Find(const views::Widget* widget);
  [[nodiscard]] bool Available() const;
  void ReleaseImages(const std::vector<KrImageId>& images);
  void Perform(KrDialogId id, const DialogAction& action);

  const raw_ref<BrowserAdapter> owner_;
  std::map<KrDialogId, Entry> entries_;
  KrDialogId next_id_ = 0;
  std::optional<DialogStyle> style_;  // As the interface last reported it.
  bool active_ = false;
  base::WeakPtrFactory<BrowserDialogs> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_BROWSER_DIALOGS_H_
