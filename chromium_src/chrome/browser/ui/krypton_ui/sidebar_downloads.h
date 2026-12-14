#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SIDEBAR_DOWNLOADS_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SIDEBAR_DOWNLOADS_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/containers/flat_map.h"
#include "base/containers/flat_set.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/single_thread_task_runner.h"
#include "components/download/public/common/download_item.h"
#include "content/public/browser/download_manager.h"
#include "krypton_ui/abi.h"
#include "ui/gfx/image/image.h"

class BrowserWindowInterface;
namespace ui {
class MenuModel;
}
namespace krypton_ui {
class NativeImages;
class WindowSession;
class SidebarDownloads final : public content::DownloadManager::Observer,
                               public download::DownloadItem::Observer {
 public:
  SidebarDownloads(BrowserWindowInterface& browser,
                   WindowSession& session,
                   NativeImages& images);
  ~SidebarDownloads() override;
  void Initialize();
  void Dismiss(KrDownloadId id);
  void Command(uint64_t id, uint32_t command);
  void CheckForHistoryFilesRemoval();
  void ClearFinished();
  void UpdateImageScale(float scale);
  std::unique_ptr<ui::MenuModel> CreateMenu(uint64_t id);
  download::DownloadItem* Find(uint64_t id) const;
  void SetLibraryChanged(base::RepeatingClosure callback);
  const base::flat_map<uint32_t, raw_ptr<download::DownloadItem>>& items()
      const {
    return items_;
  }

 private:
  void OnDownloadCreated(content::DownloadManager*,
                         download::DownloadItem*) override;
  void OnManagerInitialized() override;
  void ManagerGoingDown(content::DownloadManager*) override;
  void OnDownloadUpdated(download::DownloadItem*) override;
  void OnDownloadRemoved(download::DownloadItem*) override;
  void OnDownloadDestroyed(download::DownloadItem*) override;
  void Track(download::DownloadItem& item);
  void Schedule(uint32_t id);
  void Flush();
  void Publish(download::DownloadItem& item);
  void Remove(download::DownloadItem& item);
  void PublishAll();
  void NotifyLibraryChanged();
  using IconKey = std::pair<std::wstring, int>;
  struct IconGroup {
    base::flat_set<uint32_t> users;
    KrImageId image = 0;
    uint64_t request = 0;
    gfx::Image raster;
  };
  KrImageId DownloadIcon(const download::DownloadItem& item,
                         std::optional<IconKey>& previous);
  void ReleaseIcon(uint32_t id, const IconKey& key);
  void ClearIcons();
  void LoadShellIcon(IconKey key, uint64_t request, base::FilePath path);
  void OnEmbeddedIcon(IconKey key,
                      uint64_t request,
                      base::FilePath path,
                      float scale,
                      gfx::Image image);
  void OnIconLoaded(IconKey key, uint64_t request, gfx::Image image);
  void Recycle(uint64_t id);
  const raw_ref<BrowserWindowInterface> browser_;
  const raw_ref<WindowSession> session_;
  const raw_ref<NativeImages> images_;
  base::ScopedObservation<content::DownloadManager,
                          content::DownloadManager::Observer>
      manager_{this};
  base::ScopedMultiSourceObservation<download::DownloadItem,
                                     download::DownloadItem::Observer>
      observations_{this};
  base::flat_map<uint32_t, raw_ptr<download::DownloadItem>> items_;
  base::flat_set<uint32_t> dirty_, published_;
  base::flat_set<uint32_t> started_;
  base::flat_set<uint32_t> completed_media_;
  std::map<IconKey, IconGroup> icon_groups_;
  base::flat_map<uint32_t, IconKey> row_icons_;
  base::RepeatingClosure library_changed_;
  bool initialized_ = false, scheduled_ = false;
  bool library_dirty_ = false;
  uint64_t icon_request_ = 0;
  float image_scale_ = 1.0f;
  base::CancelableTaskTracker icon_tasks_;
  scoped_refptr<base::SingleThreadTaskRunner> icon_runner_;
  base::WeakPtrFactory<SidebarDownloads> weak_factory_{this};
};
}  // namespace krypton_ui
#endif
