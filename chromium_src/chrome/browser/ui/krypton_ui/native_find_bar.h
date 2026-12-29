// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_FIND_BAR_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_FIND_BAR_H_

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/find_bar/find_bar.h"
#include "components/find_in_page/find_notification_details.h"
#include "ui/gfx/range/range.h"

class BrowserView;
class FindBarOwner;
struct KrBrowser;

namespace content {
class WebContents;
}  // namespace content

namespace find_in_page {
class FindTabHelper;
}  // namespace find_in_page

namespace krypton_ui {

class BrowserAdapter;

// The find bar of `view`. Its interface draws it if it can, and otherwise the
// browser does.
[[nodiscard]] std::unique_ptr<FindBar> CreateFindBar(BrowserView& view);

// The find bar that the interface draws. Chromium still searches, and still
// decides when the bar is open. This keeps what the bar shows, and turns what
// the user does there into searches.
class NativeFindBar final : public FindBar {
 public:
  static void Bind(KrBrowser& host);

  NativeFindBar(BrowserAdapter& adapter, FindBarOwner& owner);
  ~NativeFindBar() override;
  NativeFindBar(const NativeFindBar&) = delete;
  NativeFindBar& operator=(const NativeFindBar&) = delete;

  // Whether the interface of `adapter` draws find bars.
  [[nodiscard]] static bool Available(const BrowserAdapter& adapter);

  // The interface is gone. The browser draws the bar from now on.
  void InterfaceClosed();

  // FindBar:
  FindBarController* GetFindBarController() const override;
  void SetFindBarController(FindBarController* controller) override;
  void Show(bool animate, bool focus) override;
  void Hide(bool animate) override;
  void SetFocusAndSelection() override;
  void ClearResults(
      const find_in_page::FindNotificationDetails& results) override;
  void StopAnimation() override;
  void MoveWindowIfNecessary() override;
  void SetFindTextAndSelectedRange(const std::u16string& find_text,
                                   const gfx::Range& selected_range) override;
  std::u16string_view GetFindText() const override;
  gfx::Range GetSelectedRange() const override;
  bool IsMatchCase() const override;
  void SetMatchCase(bool match_case) override;
  void UpdateUIForFindResult(
      const find_in_page::FindNotificationDetails& result,
      const std::u16string& find_text) override;
  void AudibleAlert() override;
  bool IsFindBarVisible() const override;
  void RestoreSavedFocus() override;
  bool HasGlobalFindPasteboard() const override;
  void UpdateFindBarForChangedWebContents() override;
  bool CanPopulateFromSelectedText() override;
  const FindBarTesting* GetFindBarTesting() const override;
  bool HasFocus() const override;
  void CloseOverlappingBubbles() override;
  views::Widget* GetHostWidget() override;

 private:
  struct Action {
    uint32_t kind = 0;  // KrFindActionKind
    uint32_t value = 0;
    uint32_t options = 0;  // KrFindOption
    std::u16string text;
  };

  [[nodiscard]] content::WebContents* contents() const;
  [[nodiscard]] find_in_page::FindTabHelper* helper() const;
  void Perform(const Action& action);
  void Search(const Action& action);
  void Scroll(uint32_t destination);
  // What this window searches with, as far as the page supports it.
  void ApplyOptions(uint32_t options);
  [[nodiscard]] uint32_t supported() const;
  void CheckPattern();
  [[nodiscard]] bool PageHasSelection() const;
  // Tells the interface once the browser has finished what it's doing, which
  // is often a few changes in a row.
  void SchedulePublish();
  void Publish();

  base::WeakPtr<BrowserAdapter> adapter_;
  const raw_ptr<FindBarOwner> owner_;
  raw_ptr<FindBarController> controller_ = nullptr;
  // Draws the bar instead when the interface can't.
  std::unique_ptr<FindBar> browser_bar_;

  std::u16string text_;
  gfx::Range selected_range_;
  uint32_t options_ = 0;  // KrFindOption
  uint64_t text_serial_ = 1;
  uint64_t focus_serial_ = 0;
  find_in_page::FindNotificationDetails result_;
  bool visible_ = false;
  bool focused_ = false;  // As the interface last reported.
  bool invalid_pattern_ = false;
  // Whether text was selected on the page since the bar opened.
  bool page_had_selection_ = false;
  // The next text to look for is what's selected on the page.
  bool text_is_selection_ = false;
  bool publish_pending_ = false;
  base::WeakPtrFactory<NativeFindBar> weak_factory_{this};
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_FIND_BAR_H_
