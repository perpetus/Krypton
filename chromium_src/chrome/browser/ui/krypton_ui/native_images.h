// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_IMAGES_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_IMAGES_H_

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/flat_map.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "krypton_ui/abi/core/types.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/image/image_skia.h"

namespace gfx {
struct VectorIcon;
}  // namespace gfx

namespace ui {
class ColorProvider;
class ImageModel;
}  // namespace ui

namespace krypton_ui {
class WindowSession;

// Window-scoped leases on Chromium's resource identities at a device scale.
// The module receives each live bitmap once, and a small one that looks like
// one it has not at all: an extension draws its icon anew for every update of
// its button, and tabs of a site share a picture. Small ones stay for a while
// after their last user, since a menu asks for the same icons whenever it
// opens.
class NativeImages {
 public:
  explicit NativeImages(WindowSession& session);
  ~NativeImages();
  NativeImages(const NativeImages&) = delete;
  NativeImages& operator=(const NativeImages&) = delete;

  [[nodiscard]] base::expected<KrImageId, std::string> Acquire(
      const ui::ImageModel& image,
      const ui::ColorProvider* colors,
      float scale);
  void Release(KrImageId id);
  void Clear();
  [[nodiscard]] base::WeakPtr<NativeImages> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

 private:
  using Key = std::pair<uint32_t, float>;
  // What the bitmap of a vector icon follows from. Drawing one gives it a new
  // resource identity every time.
  struct VectorKey {
    raw_ptr<const gfx::VectorIcon> icon;
    raw_ptr<const gfx::VectorIcon> badge;
    int size;
    SkColor color;
    float scale;
    friend auto operator<=>(const VectorKey&, const VectorKey&) = default;
  };
  // Finds a small picture again by what it shows.
  struct Look {
    size_t hash;
    int width;
    int height;
    float scale;
    friend auto operator<=>(const Look&, const Look&) = default;
  };
  struct Entry {
    KrImageId id;
    size_t references;
    gfx::ImageSkia source;
    std::optional<VectorKey> vector;
    // Only for a picture that `looks_` finds.
    SkBitmap pixels;
    std::optional<Look> look;
  };
  KrImageId Share(Entry& entry);
  void Drop(KrImageId id);

  const raw_ref<WindowSession> session_;
  std::map<Key, Entry> entries_;
  std::map<VectorKey, KrImageId> vectors_;
  std::map<Look, KrImageId> looks_;
  base::flat_map<KrImageId, Key> identities_;
  // Images without a user, the one that was used last at the end.
  std::vector<KrImageId> idle_;
  KrImageId next_id_ = 0;
  base::WeakPtrFactory<NativeImages> weak_factory_{this};
};
}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_NATIVE_IMAGES_H_
