// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_PAGE_HOST_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_PAGE_HOST_H_

#include <cstddef>
#include <cstdint>
#include <optional>

#include "krypton_ui/abi/core/types.h"
#include "krypton_ui/abi/multi_page.h"

namespace gfx {
class Point;
class Rect;
}  // namespace gfx

namespace krypton_ui {

enum class SplitAction {
  kBack,
  kForward,
  kReload,
  kCopyLink,
  kSiteSettings,
  kLayout,
  kRemove,
  kExpand,
  kAdd,
  kContextMenu,
};

// What the controls around a split's pages ask of the owner of the pages.
// Every call selects the page that the control belongs to first.
class SplitPageHost {
 public:
  virtual void SelectSplitPage(KrTabId tab) = 0;
  // `anchor` is the control, in screen coordinates.
  virtual void RunSplitAction(KrTabId tab,
                              SplitAction action,
                              const gfx::Rect& anchor,
                              int event_flags) = 0;
  // Opens the address field over `bar`, in screen coordinates.
  virtual void EditSplitAddress(KrTabId tab, const gfx::Rect& bar) = 0;

  // Moves a divider to `weight`, the share of its row before it. Returns the
  // split's new revision, or nothing for a split that has changed since.
  // `complete` ends the resize.
  virtual std::optional<uint64_t> ResizeSplit(size_t index,
                                              float weight,
                                              bool complete,
                                              KrSplitGroupId group,
                                              uint64_t revision) = 0;

  // The user drags the empty part of a bar, which moves the window.
  virtual void MoveSplitWindow(const gfx::Point& point) = 0;

  // The user moves a page to another place in its split. Points are in screen
  // coordinates.
  [[nodiscard]] virtual bool BeginSplitDrag(KrTabId tab,
                                            const gfx::Point& point) = 0;
  virtual void UpdateSplitDrag(const gfx::Point& point) = 0;
  virtual void EndSplitDrag(bool drop) = 0;

 protected:
  virtual ~SplitPageHost() = default;
};

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_SPLIT_PAGE_HOST_H_
