// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/split_chrome.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "base/containers/span.h"
#include "chrome/browser/ui/krypton_ui/native_backdrop.h"
#include "chrome/browser/ui/krypton_ui/split_chrome_style.h"
#include "chrome/browser/ui/krypton_ui/split_drag_views.h"
#include "chrome/browser/ui/krypton_ui/split_page_bar.h"
#include "chrome/browser/ui/krypton_ui/split_pane_handle.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "content/public/browser/web_contents.h"
#include "ui/compositor/layer.h"
#include "ui/views/layout/proposed_layout.h"

namespace krypton_ui {

SplitChrome::SplitChrome(MultiContentsView& view,
                         base::WeakPtr<SplitPageHost> host)
    : view_(view), host_(std::move(host)) {}

SplitChrome::~SplitChrome() = default;

// static
gfx::Rect SplitChrome::BarBounds(gfx::Rect pane) {
  pane.set_height(std::min(pane.height(), split_style::kBarHeight));
  return pane;
}

// static
gfx::Rect SplitChrome::PageBounds(gfx::Rect pane) {
  const int bar = std::min(pane.height(), split_style::kBarHeight);
  return {pane.x(), pane.y() + bar, pane.width(), pane.height() - bar};
}

gfx::Rect SplitChrome::BarBoundsInScreen(size_t slot) const {
  return bars_[slot] ? bars_[slot]->GetBoundsInScreen() : gfx::Rect();
}

void SplitChrome::Bind(size_t slot,
                       KrTabId tab,
                       content::WebContents& contents) {
  if (!bars_[slot]) {
    bars_[slot] = view_->AddChildView(std::make_unique<SplitPageBar>(host_));
    bars_[slot]->SetVisible(false);
    bars_[slot]->SetSurface(surface_, ink_);
    bars_[slot]->SetFullAddress(full_address_);
    handles_[slot] =
        view_->AddChildView(std::make_unique<SplitPaneHandle>(host_));
    handles_[slot]->SetVisible(false);
    handles_[slot]->SetColors(surface_, ink_, shadow_);
  }
  bars_[slot]->SetPage(tab, &contents);
  handles_[slot]->SetTab(tab);
}

void SplitChrome::Unbind(size_t slot) {
  if (slot < kSlots && bars_[slot]) {
    bars_[slot]->SetPage(0, nullptr);
    handles_[slot]->SetTab(0);
  }
}

void SplitChrome::SetPageColor(KrTabId tab, uint32_t color) {
  for (auto& bar : bars_) {
    if (bar && bar->tab() == tab) {
      bar->SetPageColor(color);
    }
  }
}

void SplitChrome::SetFullAddress(bool full) {
  full_address_ = full;
  for (auto& bar : bars_) {
    if (bar) {
      bar->SetFullAddress(full);
    }
  }
}

void SplitChrome::SetTheme(const NativeBackdrop& theme, float radius) {
  radius_ = radius;
  // A page without a colour of its own gets a bar in the colours of the
  // browser's own controls over pages.
  surface_ = theme.glance_button();
  ink_ = theme.glance_button_icon();
  shadow_ = theme.glance_button_shadow();
  accent_ = SkColorGetA(theme.pane_outline()) ? theme.pane_outline() : ink_;
  for (size_t slot = 0; slot < kSlots; ++slot) {
    if (bars_[slot]) {
      bars_[slot]->SetSurface(surface_, ink_);
      handles_[slot]->SetColors(surface_, ink_, shadow_);
    }
  }
  if (placeholder_) {
    placeholder_->SetStyle(accent_, radius_);
    ghost_->SetColors(surface_, ink_, shadow_);
  }
}

void SplitChrome::Append(std::span<const Pane> panes,
                         gfx::Rect available,
                         int gap,
                         bool handles,
                         std::optional<gfx::Rect> place,
                         views::ProposedLayout& layout) {
  for (size_t slot = 0; slot < kSlots; ++slot) {
    if (!bars_[slot]) {
      continue;
    }
    const auto pane = std::ranges::find(panes, slot, &Pane::slot);
    const bool show = pane != panes.end() && !pane->bounds.IsEmpty();
    gfx::Rect bar;
    gfx::Rect handle;
    if (show) {
      bar = BarBounds(pane->bounds);
      // The window's own edge takes the pointer for itself, so the handle of a
      // page that reaches it sits in the page's bar.
      gfx::Rect zone(bar.right(), bar.y(), split_style::kHandleWidth,
                     bar.height());
      zone.Offset((gap - split_style::kHandleWidth) / 2, 0);
      const bool inside = zone.right() > available.right();
      if (inside) {
        zone.set_x(bar.right() - split_style::kHandleInBar);
        zone.set_width(split_style::kHandleInBar);
      }
      bars_[slot]->SetActive(pane->selected);
      bars_[slot]->SetShape(radius_, inside ? split_style::kHandleInBar : 0);
      handles_[slot]->SetShowsDots(!inside);
      handle = handles_[slot]->Place(zone, available);
    }
    layout.child_layouts.emplace_back(bars_[slot].get(), show, bar);
    layout.child_layouts.emplace_back(handles_[slot].get(), show && handles,
                                      handle);
  }
  if (placeholder_) {
    layout.child_layouts.emplace_back(placeholder_.get(), place.has_value(),
                                      place.value_or(gfx::Rect()));
  }
}

void SplitChrome::Raise() {
  std::vector<views::View*> raised;
  raised.reserve(kSlots + 2);
  const auto add = [&](views::View* view) {
    if (view) {
      raised.push_back(view);
    }
  };
  add(placeholder_);
  for (auto& handle : handles_) {
    add(handle);
  }
  add(ghost_);
  // Each move restacks every layer of the pages, so leave them when they are
  // on top already.
  const auto& children = view_->children();
  if (raised.size() <= children.size() &&
      std::ranges::equal(raised, base::span(children).last(raised.size()))) {
    return;
  }
  for (auto* view : raised) {
    view_->ReorderChildView(view, view_->children().size() - 1);
  }
}

void SplitChrome::Hide() {
  EndDrag();
  for (size_t slot = 0; slot < kSlots; ++slot) {
    if (bars_[slot]) {
      Unbind(slot);
      bars_[slot]->SetVisible(false);
      handles_[slot]->SetVisible(false);
    }
  }
  if (placeholder_) {
    placeholder_->SetVisible(false);
  }
}

void SplitChrome::BeginDrag(content::WebContents& page, bool picture) {
  if (!ghost_) {
    placeholder_ = view_->AddChildView(std::make_unique<SplitPlaceholder>());
    placeholder_->SetVisible(false);
    placeholder_->SetStyle(accent_, radius_);
    ghost_ = view_->AddChildView(std::make_unique<SplitDragGhost>());
    ghost_->SetVisible(false);
    ghost_->SetColors(surface_, ink_, shadow_);
  }
  Raise();
  ghost_->SetPage(page, picture);
  // The handle that the drag began on keeps the pointer until it ends.
  for (auto& handle : handles_) {
    if (handle) {
      handle->SetDragging(true);
    }
  }
}

void SplitChrome::MoveDrag(gfx::Point point) {
  if (ghost_) {
    ghost_->Follow(point);
    ghost_->SetVisible(true);
  }
}

void SplitChrome::EndDrag() {
  if (ghost_) {
    ghost_->SetVisible(false);
  }
  for (size_t slot = 0; slot < kSlots; ++slot) {
    if (bars_[slot]) {
      SetMoving(slot, false);
      handles_[slot]->SetDragging(false);
    }
  }
}

void SplitChrome::SetMoving(size_t slot, bool moving) {
  if (bars_[slot]) {
    bars_[slot]->layer()->SetOpacity(moving ? 0 : 1);
  }
}

void SplitChrome::AddMovingParts(std::vector<views::View*>& parts) const {
  for (const auto& bar : bars_) {
    if (bar) {
      parts.push_back(bar);
    }
  }
  if (placeholder_) {
    parts.push_back(placeholder_);
  }
}

}  // namespace krypton_ui
