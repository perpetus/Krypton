// Copyright 2026 The Krypton Authors
// Use of this source code is governed by GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_FAVICONS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_FAVICONS_H_

#include "base/containers/flat_map.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/task/cancelable_task_tracker.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi/core/types.h"
#include "url/gurl.h"

class Profile;
namespace favicon_base {
struct FaviconImageResult;
}

namespace krypton_ui {
class NativeImages;

class LibraryFavicons {
 public:
  using Changed = base::RepeatingCallback<void(KrLibraryItemId, KrImageId)>;

  LibraryFavicons(Profile& profile, NativeImages& images);
  ~LibraryFavicons();

  KrImageId Track(KrLibraryItemId id, const GURL& page, Changed changed);
  void Remove(KrLibraryItemId id);

 private:
  struct Page {
    size_t references = 0;
    base::CancelableTaskTracker::TaskId request =
        base::CancelableTaskTracker::kBadTaskId;
    GURL icon;
  };
  struct Icon {
    KrImageId id;
    size_t references;
  };
  struct Row {
    GURL page;
    Changed changed;
  };

  void Ready(const GURL& page, const favicon_base::FaviconImageResult& result);
  KrImageId ImageFor(const Page& page) const;

  const raw_ref<Profile> profile_;
  const raw_ref<NativeImages> images_;
  base::flat_map<KrLibraryItemId, Row> rows_;
  base::flat_map<GURL, Page> pages_;
  base::flat_map<GURL, Icon> icons_;
  base::CancelableTaskTracker tasks_;
  base::WeakPtrFactory<LibraryFavicons> weak_{this};
};
}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_LIBRARY_FAVICONS_H_
