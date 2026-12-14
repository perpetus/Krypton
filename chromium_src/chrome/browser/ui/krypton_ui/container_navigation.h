// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_CONTAINER_NAVIGATION_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_CONTAINER_NAVIGATION_H_

#include <optional>

#include "content/public/browser/storage_partition_config.h"

struct NavigateParams;

namespace krypton_ui {

std::optional<content::StoragePartitionConfig> GetSpaceContainerPartition(
    const NavigateParams& params);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_CONTAINER_NAVIGATION_H_
