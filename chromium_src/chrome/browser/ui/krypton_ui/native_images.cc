// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/native_images.h"

#include <cmath>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/hash/hash.h"
#include "base/numerics/safe_conversions.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_variant.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/gfx/skia_span_util.h"
#include "ui/gfx/vector_icon_types.h"

namespace krypton_ui {
namespace {

// Enough for the icons of a few menus: at most a few hundred kilobytes.
constexpr size_t kIdleImages = 64;
constexpr int kIdleImageSize = 48;

}  // namespace

NativeImages::NativeImages(WindowSession& session) : session_(session) {}
NativeImages::~NativeImages() {
  Clear();
}

base::expected<KrImageId, std::string> NativeImages::Acquire(
    const ui::ImageModel& image,
    const ui::ColorProvider* colors,
    float scale) {
  if (image.IsEmpty()) {
    return KrImageId{0};
  }
  const auto* api = session_->api();
  if (!api || !std::isfinite(scale) || scale <= 0) {
    return base::unexpected(
        "Cannot publish an image without a native shell and scale.");
  }
  std::optional<VectorKey> vector;
  if (image.IsVectorIcon()) {
    const auto model = image.GetVectorIcon();
    vector =
        VectorKey{model.vector_icon(), model.badge_icon(), model.icon_size(),
                  model.color().ResolveToSkColor(colors), scale};
    if (const auto found = vectors_.find(*vector); found != vectors_.end()) {
      return Share(entries_.at(identities_.at(found->second)));
    }
  }
  auto raster = image.Rasterize(colors);
  if (raster.isNull()) {
    return base::unexpected("Chromium could not rasterize a native image.");
  }
  const auto& bitmap = raster.GetRepresentation(scale).GetBitmap();
  const Key key{bitmap.getGenerationID(), scale};
  if (const auto found = entries_.find(key); found != entries_.end()) {
    return Share(found->second);
  }
  if (next_id_ == std::numeric_limits<KrImageId>::max()) {
    return base::unexpected("Native image identities are exhausted.");
  }
  SkBitmap pixels;
  if (!pixels.tryAllocPixels(
          SkImageInfo::MakeN32Premul(bitmap.width(), bitmap.height())) ||
      !bitmap.readPixels(pixels.pixmap()) ||
      !base::IsValueInRangeForNumericType<int32_t>(pixels.rowBytes())) {
    return base::unexpected(
        "Cannot convert a native image to premultiplied BGRA.");
  }
  std::optional<Look> look;
  if (!vector && raster.width() <= kIdleImageSize &&
      raster.height() <= kIdleImageSize) {
    const auto shown = gfx::SkPixmapToSpan(pixels.pixmap());
    look = Look{base::FastHash(shown), pixels.width(), pixels.height(), scale};
    if (const auto found = looks_.find(*look); found != looks_.end()) {
      auto& entry = entries_.at(identities_.at(found->second));
      if (gfx::SkPixmapToSpan(entry.pixels.pixmap()) == shown) {
        return Share(entry);
      }
      // Another picture has the same hash.
      look.reset();
    }
  }
  const KrImage value{sizeof(KrImage),
                      ++next_id_,
                      pixels.width(),
                      pixels.height(),
                      base::checked_cast<int32_t>(pixels.rowBytes()),
                      static_cast<const uint8_t*>(pixels.getPixels())};
  api->put_image(api->self, &value);
  if (vector) {
    vectors_.emplace(*vector, value.id);
  }
  if (look) {
    looks_.emplace(*look, value.id);
  } else {
    pixels.reset();
  }
  entries_.emplace(key, Entry{value.id, 1, std::move(raster), std::move(vector),
                              std::move(pixels), std::move(look)});
  identities_.emplace(value.id, key);
  return value.id;
}

KrImageId NativeImages::Share(Entry& entry) {
  if (++entry.references == 1) {
    std::erase(idle_, entry.id);
  }
  return entry.id;
}

void NativeImages::Release(KrImageId id) {
  if (!id) {
    return;
  }
  const auto identity = identities_.find(id);
  CHECK(identity != identities_.end());
  const auto entry = entries_.find(identity->second);
  CHECK(entry != entries_.end());
  CHECK(entry->second.references);
  if (--entry->second.references) {
    return;
  }
  const auto size = entry->second.source.size();
  if (size.width() > kIdleImageSize || size.height() > kIdleImageSize) {
    Drop(id);
    return;
  }
  idle_.push_back(id);
  if (idle_.size() > kIdleImages) {
    const auto oldest = idle_.front();
    idle_.erase(idle_.begin());
    Drop(oldest);
  }
}

void NativeImages::Drop(KrImageId id) {
  if (const auto* api = session_->api()) {
    api->drop_image(api->self, id);
  }
  const auto identity = identities_.find(id);
  const auto entry = entries_.find(identity->second);
  if (entry->second.vector) {
    vectors_.erase(*entry->second.vector);
  }
  if (entry->second.look) {
    looks_.erase(*entry->second.look);
  }
  entries_.erase(entry);
  identities_.erase(identity);
}

void NativeImages::Clear() {
  if (const auto* api = session_->api()) {
    for (const auto& [id, key] : identities_) {
      api->drop_image(api->self, id);
    }
  }
  entries_.clear();
  vectors_.clear();
  looks_.clear();
  identities_.clear();
  idle_.clear();
}

}  // namespace krypton_ui
