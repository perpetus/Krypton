// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_launch/start_window_painter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "base/check_op.h"
#include "chrome/app/krypton_launch/start_window_record.h"

namespace krypton_launch {
namespace {

struct Color {
  float red = 0;
  float green = 0;
  float blue = 0;
};

Color FromArgb(uint32_t argb) {
  return {static_cast<float>((argb >> 16) & 0xFF),
          static_cast<float>((argb >> 8) & 0xFF),
          static_cast<float>(argb & 0xFF)};
}

Color Mix(const Color& from, const Color& to, float amount) {
  return {std::lerp(from.red, to.red, amount),
          std::lerp(from.green, to.green, amount),
          std::lerp(from.blue, to.blue, amount)};
}

uint32_t Channel(float value) {
  return static_cast<uint32_t>(std::clamp(value, 0.0f, 255.0f) + 0.5f);
}

// Premultiplied pixel of an opaque colour covering `coverage` of it.
uint32_t Pixel(const Color& color, float coverage = 1) {
  return (Channel(255 * coverage) << 24) |
         (Channel(color.red * coverage) << 16) |
         (Channel(color.green * coverage) << 8) |
         Channel(color.blue * coverage);
}

struct RoundedRect {
  float left = 0;
  float top = 0;
  float right = 0;
  float bottom = 0;
  float top_radius = 0;
  float bottom_radius = 0;

  // How much of the pixel at (x, y) lies inside, from 0 to 1.
  [[nodiscard]] float Coverage(int x, int y) const {
    const float center_x = static_cast<float>(x) + 0.5f;
    const float center_y = static_cast<float>(y) + 0.5f;
    if (center_x < left || center_x > right || center_y < top ||
        center_y > bottom) {
      return 0;
    }
    float radius = 0;
    float beyond_y = 0;
    if (center_y < top + top_radius) {
      radius = top_radius;
      beyond_y = top + radius - center_y;
    } else if (center_y > bottom - bottom_radius) {
      radius = bottom_radius;
      beyond_y = center_y - (bottom - radius);
    } else {
      return 1;
    }
    const float beyond_x =
        std::max(left + radius - center_x, center_x - (right - radius));
    if (beyond_x <= 0) {
      return 1;
    }
    return std::clamp(radius + 0.5f - std::hypot(beyond_x, beyond_y), 0.0f,
                      1.0f);
  }
};

RoundedRect WindowShape(const StartWindowRecord& record) {
  const auto radius = static_cast<float>(record.window_radius);
  return {.right = static_cast<float>(record.frame.width()),
          .bottom = static_cast<float>(record.frame.height()),
          .top_radius = radius,
          .bottom_radius = radius};
}

RoundedRect CardShape(const StartWindowRecord& record) {
  return {.left = static_cast<float>(record.card.left),
          .top = static_cast<float>(record.card.top),
          .right = static_cast<float>(record.card.right),
          .bottom = static_cast<float>(record.card.bottom),
          .top_radius = static_cast<float>(record.card_top_radius),
          .bottom_radius = static_cast<float>(record.card_bottom_radius)};
}

using Pixels = base::span<uint32_t>;

Pixels Row(Pixels pixels, int width, int y) {
  return pixels.subspan(static_cast<size_t>(y) * static_cast<size_t>(width),
                        static_cast<size_t>(width));
}

// Fills `row` with the frame's opaque colours at height `y`, starting at column
// `first_x` of the frame: the corner colours, interpolated. Fixed point keeps a
// whole 4K window within a few milliseconds.
void FillFrameColors(const StartWindowRecord& record,
                     Pixels row,
                     int first_x,
                     int y) {
  const float down = static_cast<float>(y) /
                     static_cast<float>(std::max(1, record.frame.height() - 1));
  const auto& corners = record.frame_colors;
  const Color left = Mix(FromArgb(corners[0]), FromArgb(corners[2]), down);
  if (corners[0] == corners[1] && corners[2] == corners[3]) {
    std::ranges::fill(row, Pixel(left));
    return;
  }
  const Color right = Mix(FromArgb(corners[1]), FromArgb(corners[3]), down);
  constexpr float kOne = 65536;
  const auto columns =
      static_cast<float>(std::max(1, record.frame.width() - 1));
  struct Ramp {
    Ramp(float from, float to, float columns, int first_x)
        : step(static_cast<int32_t>((to - from) / columns * kOne)),
          value(static_cast<int32_t>((from + 0.5f) * kOne) + step * first_x) {}
    [[nodiscard]] uint32_t Next() {
      const auto channel =
          static_cast<uint32_t>(std::clamp(value >> 16, 0, 255));
      value += step;
      return channel;
    }
    int32_t step;
    int32_t value;
  };
  Ramp red(left.red, right.red, columns, first_x);
  Ramp green(left.green, right.green, columns, first_x);
  Ramp blue(left.blue, right.blue, columns, first_x);
  for (uint32_t& pixel : row) {
    pixel = 0xFF000000 | (red.Next() << 16) | (green.Next() << 8) | blue.Next();
  }
}

// Scales an opaque or empty pixel to `coverage`.
void Cover(uint32_t& pixel, float coverage) {
  if (coverage < 1 && (pixel >> 24) == 0xFF) {
    pixel = Pixel(FromArgb(pixel), coverage);
  }
}

// Blends `color` over the opaque pixels inside `shape`.
void FillShape(const StartWindowRecord& record,
               Pixels pixels,
               const RoundedRect& shape,
               const Color& color,
               float opacity) {
  const int width = record.frame.width();
  const int first_row = std::max(0, static_cast<int>(shape.top));
  const int last_row = std::min(record.frame.height(),
                                static_cast<int>(std::ceil(shape.bottom)));
  const int first_column = std::max(0, static_cast<int>(shape.left));
  const int last_column =
      std::min(width, static_cast<int>(std::ceil(shape.right)));
  for (int y = first_row; y < last_row; ++y) {
    const Pixels row = Row(pixels, width, y);
    for (int x = first_column; x < last_column; ++x) {
      uint32_t& pixel = row[static_cast<size_t>(x)];
      const float amount = shape.Coverage(x, y) * opacity;
      if (amount > 0 && (pixel >> 24) == 0xFF) {
        pixel = Pixel(Mix(FromArgb(pixel), color, amount));
      }
    }
  }
}

// Neutral shapes standing in for the controls. The host knows only how much
// room the interface leaves around the page, so they suggest a sidebar or bars
// and never the user's tabs. All sizes are in DIPs.
class Placeholders {
 public:
  Placeholders(const StartWindowRecord& record, Pixels pixels)
      : record_(record),
        pixels_(pixels),
        scale_(static_cast<float>(record.dpi) / 96) {
    const Color frame = FromArgb(record.frame_colors[0]);
    const float luminance =
        0.299f * frame.red + 0.587f * frame.green + 0.114f * frame.blue;
    const bool dark = luminance < 128;
    color_ = dark ? Color{255, 255, 255} : Color{0, 0, 0};
    strength_ = dark ? 0.07f : 0.055f;
  }

  void Draw() {
    const float width = Dip(record_.frame.width());
    const float height = Dip(record_.frame.height());
    const float left = Dip(record_.card.left);
    const float right = width - Dip(record_.card.right);
    const float top = Dip(record_.card.top);
    const bool left_sidebar = left >= kMinSidebar;
    const bool right_sidebar = !left_sidebar && right >= kMinSidebar;
    if (left_sidebar) {
      Sidebar(0, left, height);
    } else if (right_sidebar) {
      Sidebar(width - right, right, height);
    }
    if (top >= kMinBar) {
      const float bar_left = left_sidebar ? left : 0;
      const float bar_right = right_sidebar ? width - right : width;
      Bars(bar_left, bar_right - bar_left, top);
    }
  }

 private:
  // Thinner gaps are only margins around the page, as in compact mode.
  static constexpr float kMinSidebar = 120;
  static constexpr float kMinBar = 32;

  [[nodiscard]] float Dip(int32_t pixels) const {
    return static_cast<float>(pixels) / scale_;
  }

  void Pill(float x,
            float y,
            float width,
            float height,
            float radius,
            float strength = 1) {
    if (width <= 0 || height <= 0) {
      return;
    }
    FillShape(record_, pixels_,
              {.left = x * scale_,
               .top = y * scale_,
               .right = (x + width) * scale_,
               .bottom = (y + height) * scale_,
               .top_radius = radius * scale_,
               .bottom_radius = radius * scale_},
              color_, strength_ * strength);
  }

  // An address field, then tab rows that fade out down the sidebar.
  void Sidebar(float x, float width, float height) {
    constexpr float kMargin = 10;
    constexpr float kRowHeight = 32;
    constexpr float kRowStep = 38;
    constexpr int kRows = 6;
    const float inner = width - 2 * kMargin;
    float y = 46;
    Pill(x + kMargin, y, inner, 34, 9);
    y += 34 + 18;
    for (int row = 0; row < kRows && y + kRowHeight < height - kMargin; ++row) {
      Pill(x + kMargin, y, inner, kRowHeight, 8,
           0.8f * (1 - static_cast<float>(row) / kRows));
      y += kRowStep;
    }
  }

  // One bar holds the address field; a taller gap has a row of tabs above it.
  void Bars(float x, float width, float height) {
    constexpr float kTabRow = 40;
    constexpr float kTabWidth = 180;
    constexpr int kTabs = 3;
    float bar_top = 0;
    if (height >= 2 * kMinBar) {
      bar_top = std::min(kTabRow, height / 2);
      for (int tab = 0; tab < kTabs; ++tab) {
        const float left = 12 + static_cast<float>(tab) * (kTabWidth + 6);
        if (left + kTabWidth > width - 150) {  // Leave the window buttons free.
          break;
        }
        Pill(x + left, 7, kTabWidth, bar_top - 11, 8,
             0.9f * (1 - static_cast<float>(tab) / kTabs));
      }
    }
    const float bar_height = height - bar_top;
    const float field_height = std::min(30.0f, bar_height - 8);
    const float field_width = std::min(width * 0.45f, 620.0f);
    Pill(x + (width - field_width) / 2,
         bar_top + (bar_height - field_height) / 2, field_width, field_height,
         9);
  }

  const StartWindowRecord& record_;
  const Pixels pixels_;
  const float scale_;
  Color color_;
  float strength_ = 0;
};

}  // namespace

void PaintFrame(const StartWindowRecord& record, base::span<uint32_t> pixels) {
  const int width = record.frame.width();
  const int height = record.frame.height();
  CHECK_EQ(pixels.size(),
           static_cast<size_t>(width) * static_cast<size_t>(height));
  const RoundedRect window = WindowShape(record);
  const RoundedRect card = CardShape(record);
  for (int y = 0; y < height; ++y) {
    FillFrameColors(record, Row(pixels, width, y), 0, y);
  }
  Placeholders(record, pixels).Draw();

  // Cut the hole only where the page covers a pixel completely. Its antialiased
  // corners blend over the frame, just as the real page's do.
  for (int y = record.card.top; y < record.card.bottom; ++y) {
    const Pixels hole = Row(pixels, width, y)
                            .subspan(static_cast<size_t>(record.card.left),
                                     static_cast<size_t>(record.card.width()));
    if (y >= record.card.top + record.card_top_radius &&
        y < record.card.bottom - record.card_bottom_radius) {
      std::ranges::fill(hole, 0u);
      continue;
    }
    int x = record.card.left;
    for (uint32_t& pixel : hole) {
      if (card.Coverage(x++, y) >= 1) {
        pixel = 0;
      }
    }
  }

  // Round the window's corners last, over whatever is there.
  const int radius = std::min({record.window_radius, width / 2, height / 2});
  for (int offset_y = 0; offset_y < radius; ++offset_y) {
    for (const int y : {offset_y, height - 1 - offset_y}) {
      const Pixels row = Row(pixels, width, y);
      for (int offset_x = 0; offset_x < radius; ++offset_x) {
        for (const int x : {offset_x, width - 1 - offset_x}) {
          Cover(row[static_cast<size_t>(x)], window.Coverage(x, y));
        }
      }
    }
  }
}

void PaintCard(const StartWindowRecord& record, base::span<uint32_t> pixels) {
  const int width = record.card.width();
  const int height = record.card.height();
  CHECK_EQ(pixels.size(),
           static_cast<size_t>(width) * static_cast<size_t>(height));
  const RoundedRect window = WindowShape(record);
  const RoundedRect card = CardShape(record);
  for (int row_index = 0; row_index < height; ++row_index) {
    const Pixels row = Row(pixels, width, row_index);
    const int y = row_index + record.card.top;
    if (record.page_color) {
      std::ranges::fill(row, record.page_color);
    } else {
      FillFrameColors(record, row, record.card.left, y);
    }
    // Only rows near the page's or the window's rounded corners have edges.
    if (row_index >= record.card_top_radius &&
        row_index < height - record.card_bottom_radius &&
        y >= record.window_radius &&
        y < record.frame.height() - record.window_radius) {
      continue;
    }
    int x = record.card.left;
    for (uint32_t& pixel : row) {
      Cover(pixel, std::min(card.Coverage(x, y), window.Coverage(x, y)));
      ++x;
    }
  }
}

}  // namespace krypton_launch
