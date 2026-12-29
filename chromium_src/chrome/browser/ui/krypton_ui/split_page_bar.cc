// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/split_page_bar.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/krypton_ui/split_button.h"
#include "chrome/browser/ui/krypton_ui/split_chrome_style.h"
#include "chrome/browser/ui/krypton_ui/split_pane_handle.h"
#include "chrome/common/webui_url_constants.h"
#include "components/url_formatter/elide_url.h"
#include "components/url_formatter/url_formatter.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "url/gurl.h"

namespace krypton_ui {
namespace {

bool IsBlankPage(const GURL& url) {
  return url.is_empty() || url.IsAboutBlank() ||
         (url.SchemeIs("chrome") &&
          (url.host() == chrome::kChromeUINewTabHost ||
           url.host() == chrome::kChromeUINewTabPageHost));
}

std::u16string AddressText(const GURL& url, bool full) {
  if (IsBlankPage(url)) {
    return u"Search or enter an address";
  }
  if (!full && url.SchemeIsHTTPOrHTTPS()) {
    return url_formatter::FormatUrlForDisplayOmitSchemePathAndTrivialSubdomains(
        url);
  }
  return url_formatter::FormatUrl(url);
}

}  // namespace

// The address in the middle of a bar. A click edits it in place.
class SplitAddressButton final : public views::Button {
  METADATA_HEADER(SplitAddressButton, views::Button)

 public:
  explicit SplitAddressButton(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetFocusBehavior(FocusBehavior::ACCESSIBLE_ONLY);
    SetRequestFocusOnPress(false);
    SetAnimateOnStateChange(true);
    SetAnimationDuration(split_style::kButtonFade);
    const gfx::FontList base;
    font_ = base.Derive(split_style::kAddressFontSize - base.GetFontSize(),
                        gfx::Font::NORMAL, gfx::Font::Weight::MEDIUM);
    GetViewAccessibility().SetName(u"Address");
  }

  // Returns whether the text changed.
  bool SetText(std::u16string text, std::u16string whole) {
    if (text_ == text) {
      return false;
    }
    text_ = std::move(text);
    text_width_ = gfx::GetStringWidth(text_, font_);
    SetTooltipText(whole);
    GetViewAccessibility().SetValue(whole);
    SchedulePaint();
    return true;
  }

  void SetInk(SkColor ink) {
    if (std::exchange(ink_, ink) != ink) {
      SchedulePaint();
    }
  }

  [[nodiscard]] int TextWidth() const {
    return text_width_ + 2 * split_style::kAddressPadding;
  }

 protected:
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const float fill =
        GetState() == STATE_PRESSED
            ? split_style::kPressedFill
            : static_cast<float>(hover_animation().GetCurrentValue()) *
                  split_style::kHoverFill;
    if (fill > 0) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(SplitInk(ink_, fill));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()),
                            split_style::kButtonRadius, flags);
    }
    gfx::Rect text = GetLocalBounds();
    text.Inset(gfx::Insets::VH(0, split_style::kAddressPadding));
    canvas->DrawStringRectWithFlags(
        text_, font_, SplitInk(ink_, split_style::kAddressOpacity), text,
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  std::u16string text_;
  gfx::FontList font_;
  // Measured once per text. A bar lays out for every step of a divider.
  int text_width_ = 0;
  SkColor ink_ = SK_ColorBLACK;
};

BEGIN_METADATA(SplitAddressButton)
END_METADATA

SplitPageBar::SplitPageBar(base::WeakPtr<SplitPageHost> host)
    : views::AnimationDelegateViews(this), host_(std::move(host)) {
  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
  SetFocusBehavior(FocusBehavior::NEVER);
  GetViewAccessibility().SetRole(ax::mojom::Role::kToolbar);
  GetViewAccessibility().SetName(u"Page controls");
  fade_.SetDuration(split_style::kColorFade);

  const auto button = [this](SplitAction action, SplitGlyph glyph,
                             const std::u16string& name) {
    auto* view = AddChildView(std::make_unique<SplitButton>(
        views::Button::PressedCallback(), glyph, name));
    view->SetCallback(base::BindRepeating(
        [](SplitPageBar* bar, SplitAction action, const views::View* source,
           const ui::Event& event) { bar->Run(action, source, event.flags()); },
        base::Unretained(this), action, base::Unretained(view)));
    return view;
  };
  back_ = button(SplitAction::kBack, SplitGlyph::kBack, u"Back");
  forward_ = button(SplitAction::kForward, SplitGlyph::kForward, u"Forward");
  // A click with Ctrl or the middle button opens the page in a new tab.
  for (auto* view : {back_.get(), forward_.get()}) {
    view->SetTriggerableEventFlags(ui::EF_LEFT_MOUSE_BUTTON |
                                   ui::EF_MIDDLE_MOUSE_BUTTON);
  }
  reload_ = button(SplitAction::kReload, SplitGlyph::kReload, u"Reload");
  copy_ = button(SplitAction::kCopyLink, SplitGlyph::kCopyLink, u"Copy link");
  address_ =
      AddChildView(std::make_unique<SplitAddressButton>(base::BindRepeating(
          [](SplitPageBar* bar) {
            if (bar->host_ && bar->tab_) {
              bar->host_->EditSplitAddress(bar->tab_, bar->GetBoundsInScreen());
            }
          },
          base::Unretained(this))));
  site_ = button(SplitAction::kSiteSettings, SplitGlyph::kSiteSettings,
                 u"Site settings");
  layout_ = button(SplitAction::kLayout, SplitGlyph::kLayout, u"Split layout");
  remove_ =
      button(SplitAction::kRemove, SplitGlyph::kRemove, u"Remove from split");
  Refresh();
}

SplitPageBar::~SplitPageBar() = default;

void SplitPageBar::SetPage(KrTabId tab, content::WebContents* contents) {
  if (tab_ == tab && web_contents() == contents) {
    return;
  }
  tab_ = tab;
  Observe(contents);
  // A new page starts with its own colour instead of fading from another's.
  page_color_ = 0;
  fade_.Stop();
  to_ = surface_;
  ApplyColors();
  Refresh();
}

void SplitPageBar::SetActive(bool active) {
  if (std::exchange(active_, active) != active) {
    Refresh();
  }
}

void SplitPageBar::SetFullAddress(bool full) {
  if (std::exchange(full_address_, full) != full) {
    Refresh();
  }
}

void SplitPageBar::SetSurface(SkColor surface, SkColor ink) {
  if (surface_ == surface && ink_ == ink) {
    return;
  }
  surface_ = surface;
  ink_ = ink;
  if (!page_color_) {
    fade_.Stop();
    to_ = surface;
    ApplyColors();
  }
}

void SplitPageBar::SetPageColor(uint32_t color) {
  if (std::exchange(page_color_, color) != color) {
    FadeTo(color ? color : surface_);
  }
}

void SplitPageBar::SetShape(float radius, int end_inset) {
  if (std::exchange(radius_, radius) != radius) {
    SchedulePaint();
  }
  if (std::exchange(end_inset_, end_inset) != end_inset) {
    InvalidateLayout();
    SchedulePaint();
  }
}

bool SplitPageBar::OnMousePressed(const ui::MouseEvent& event) {
  press_ = event.location();
  pressed_ = event.IsOnlyLeftMouseButton();
  return true;
}

bool SplitPageBar::OnMouseDragged(const ui::MouseEvent& event) {
  if (pressed_ && ExceededDragThreshold(event.location() - press_)) {
    pressed_ = false;
    if (host_) {
      auto point = press_;
      ConvertPointToScreen(this, &point);
      host_->MoveSplitWindow(point);
    }
  }
  return true;
}

void SplitPageBar::OnMouseReleased(const ui::MouseEvent& event) {
  if (!host_ || !tab_) {
    return;
  }
  if (event.IsOnlyRightMouseButton()) {
    auto point = event.location();
    ConvertPointToScreen(this, &point);
    host_->RunSplitAction(tab_, SplitAction::kContextMenu,
                          gfx::Rect(point, gfx::Size(1, 1)), event.flags());
    return;
  }
  if (std::exchange(pressed_, false)) {
    host_->SelectSplitPage(tab_);
  }
}

void SplitPageBar::OnMouseCaptureLost() {
  pressed_ = false;
}

void SplitPageBar::Layout(PassKey) {
  const int button = split_style::kButtonSize;
  const int step = button + split_style::kBarGap;
  const int top = split_style::kBarPadding;
  const bool narrow = width() < split_style::kNarrowBar;
  int start = split_style::kBarPadding;
  int end = width() - split_style::kBarPadding - end_inset_;
  const auto from_start = [&](SplitButton* view) {
    view->SetBounds(start, top, button, button);
    start += step;
  };
  const auto from_end = [&](SplitButton* view) {
    view->SetBounds(end - button, top, button, button);
    end -= step;
  };
  from_start(back_);
  from_start(forward_);
  if (!narrow) {
    // Hidden buttons keep their place, so that nothing moves when the user
    // changes pages.
    from_start(reload_);
  }
  from_end(remove_);
  if (!narrow) {
    from_end(layout_);
  }
  from_end(site_);

  const int copy = narrow ? 0 : button;
  const int room = std::max(0, end - start - copy);
  const int text =
      std::min(room, std::max(address_->TextWidth(),
                              std::min(room, split_style::kAddressMinimum)));
  int x = start + (end - start - copy - text) / 2;
  if (copy) {
    copy_->SetBounds(x, top, button, button);
    x += copy;
  }
  address_->SetBounds(x, top, text, button);
}

void SplitPageBar::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  if ((previous_bounds.width() < split_style::kNarrowBar) !=
      (width() < split_style::kNarrowBar)) {
    Refresh();
  }
}

void SplitPageBar::AnimationProgressed(const gfx::Animation* animation) {
  ApplyColors();
}

void SplitPageBar::AnimationEnded(const gfx::Animation* animation) {
  ApplyColors();
}

void SplitPageBar::OnPaint(gfx::Canvas* canvas) {
  const SkVector corner{radius_, radius_};
  const SkVector none{0, 0};
  const SkVector corners[] = {corner, corner, none, none};
  SkRRect shape;
  shape.setRectRadii(gfx::RectToSkRect(GetLocalBounds()), corners);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(Surface());
  canvas->DrawPath(SkPath::RRect(shape), flags);
  if (end_inset_ > 0) {
    SplitPaneHandle::PaintDots(
        *canvas, gfx::Rect(width() - end_inset_, 0, end_inset_, height()),
        shown_ink_);
  }
}

void SplitPageBar::DidStartLoading() {
  Refresh();
}

void SplitPageBar::DidStopLoading() {
  Refresh();
}

void SplitPageBar::DidStartNavigation(content::NavigationHandle* navigation) {
  Refresh();
}

void SplitPageBar::DidFinishNavigation(content::NavigationHandle* navigation) {
  Refresh();
}

void SplitPageBar::NavigationEntriesDeleted() {
  Refresh();
}

void SplitPageBar::Refresh() {
  auto* contents = web_contents();
  const GURL url = contents ? contents->GetVisibleURL() : GURL();
  const bool narrow = width() < split_style::kNarrowBar;
  back_->SetEnabled(contents && contents->GetController().CanGoBack());
  forward_->SetEnabled(contents && contents->GetController().CanGoForward());
  const bool loading = contents && contents->ShouldShowLoadingUI();
  reload_->SetGlyph(loading ? SplitGlyph::kStop : SplitGlyph::kReload,
                    loading ? u"Stop loading" : u"Reload");
  reload_->SetVisible(active_ && !narrow);
  copy_->SetVisible(!narrow && !IsBlankPage(url));
  site_->SetVisible(active_);
  layout_->SetVisible(active_ && !narrow);
  if (address_->SetText(AddressText(url, full_address_),
                        IsBlankPage(url) ? std::u16string()
                                         : base::UTF8ToUTF16(url.spec()))) {
    InvalidateLayout();
  }
}

SkColor SplitPageBar::Surface() const {
  return fade_.is_animating() ? gfx::Tween::ColorValueBetween(
                                    fade_.GetCurrentValue(), from_, to_)
                              : to_;
}

void SplitPageBar::ApplyColors() {
  const SkColor surface = Surface();
  SkColor ink = ink_;
  if (page_color_) {
    ink = color_utils::GetRelativeLuminance(surface) >
                  split_style::kDarkInkLuminance
              ? SK_ColorBLACK
              : SK_ColorWHITE;
  }
  for (auto* button : {back_.get(), forward_.get(), reload_.get(), copy_.get(),
                       site_.get(), layout_.get(), remove_.get()}) {
    button->SetInk(ink);
  }
  address_->SetInk(ink);
  shown_ink_ = ink;
  SchedulePaint();
}

void SplitPageBar::FadeTo(SkColor surface) {
  // A page that changes its colour again at once, as while it scrolls, follows
  // without a fade.
  const bool settled = !fade_.is_animating();
  from_ = Surface();
  fade_.Stop();
  to_ = surface;
  if (settled && from_ != to_ && GetWidget() && IsDrawn() &&
      gfx::Animation::ShouldRenderRichAnimation()) {
    fade_.Start();
  }
  ApplyColors();
}

void SplitPageBar::Run(SplitAction action,
                       const views::View* source,
                       int event_flags) {
  if (host_ && tab_) {
    host_->RunSplitAction(tab_, action, source->GetBoundsInScreen(),
                          event_flags);
  }
}

BEGIN_METADATA(SplitPageBar)
END_METADATA

}  // namespace krypton_ui
