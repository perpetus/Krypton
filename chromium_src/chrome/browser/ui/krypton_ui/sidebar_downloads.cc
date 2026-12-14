#include "chrome/browser/ui/krypton_ui/sidebar_downloads.h"

#include <shobjidl.h>
#include <windows.h>

#include <commctrl.h>
#include <commoncontrols.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <tuple>
#include <utility>
#include <vector>

#include "base/containers/fixed_flat_set.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/win/scoped_gdi_object.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/download/download_item_model.h"
#include "chrome/browser/download/download_ui_context_menu.h"
#include "chrome/browser/icon_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/krypton_ui/native_images.h"
#include "chrome/browser/ui/krypton_ui/quick_window.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/grit/generated_resources.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/download_item_utils.h"
#include "content/public/browser/web_contents.h"
#include "skia/ext/image_operations.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/base_window.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/gfx/win/icon_util.h"
#include "ui/menus/simple_menu_model.h"

namespace krypton_ui {
namespace {
uint32_t FileGroup(const download::DownloadItem& item) {
  constexpr auto kDocuments = base::MakeFixedFlatSet<std::string_view>(
      {".pdf", ".doc", ".docx", ".xls", ".xlsx", ".ppt", ".pptx", ".txt", ".md",
       ".rtf", ".odt", ".ods", ".odp", ".csv", ".epub", ".pages", ".numbers",
       ".key"});
  constexpr auto kArchives = base::MakeFixedFlatSet<std::string_view>(
      {".zip", ".rar", ".7z", ".tar", ".gz", ".bz2", ".xz", ".tgz", ".zst"});
  constexpr auto kApps = base::MakeFixedFlatSet<std::string_view>(
      {".dmg", ".pkg", ".exe", ".msi", ".app", ".deb", ".rpm", ".appimage",
       ".apk", ".jar"});
  const std::string mime = item.GetMimeType();
  const std::string extension = base::ToLowerASCII(
      base::WideToUTF8(item.GetTargetFilePath().FinalExtension()));
  if (mime.starts_with("image/")) {
    return KR_DOWNLOAD_FILE_IMAGE;
  }
  if (mime.starts_with("video/") || extension == ".mkv") {
    return KR_DOWNLOAD_FILE_VIDEO;
  }
  if (mime.starts_with("audio/") || extension == ".ogg") {
    return KR_DOWNLOAD_FILE_AUDIO;
  }
  if (kDocuments.contains(extension)) {
    return KR_DOWNLOAD_FILE_DOCUMENT;
  }
  if (kArchives.contains(extension)) {
    return KR_DOWNLOAD_FILE_ARCHIVE;
  }
  return kApps.contains(extension) ? KR_DOWNLOAD_FILE_APP
                                   : KR_DOWNLOAD_FILE_OTHER;
}

constexpr int kRecycleDownload = 0x4b530001;
// The finished download badge is drawn at badgeSize * badgeScale (20 * 2).
constexpr int kDownloadIconDip = 40;

bool HasCompletedFile(const download::DownloadItem* item) {
  return item && item->GetState() == download::DownloadItem::COMPLETE &&
         !item->GetFileExternallyRemoved() &&
         !item->GetTargetFilePath().empty();
}

bool IsDownloadFile(const base::FilePath& path) {
  const DWORD attributes = ::GetFileAttributesW(path.value().c_str());
  return attributes != INVALID_FILE_ATTRIBUTES &&
         !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

gfx::Image ResizeDownloadIcon(const SkBitmap& source, int pixels) {
  if (source.drawsNothing()) {
    return {};
  }
  const SkBitmap bitmap =
      source.width() == pixels && source.height() == pixels
          ? source
          : skia::ImageOperations::Resize(
                source, skia::ImageOperations::RESIZE_BEST, pixels, pixels);
  if (bitmap.drawsNothing()) {
    return {};
  }
  gfx::ImageSkia image(gfx::ImageSkiaRep(bitmap, 1.0f));
  image.MakeThreadSafe();
  return gfx::Image(image);
}

SkBitmap CachedFileIcon(const base::FilePath& path, int pixels) {
  if (!IsDownloadFile(path)) {
    return {};
  }
  Microsoft::WRL::ComPtr<IShellItemImageFactory> factory;
  if (FAILED(::SHCreateItemFromParsingName(path.value().c_str(), nullptr,
                                           IID_PPV_ARGS(&factory)))) {
    return {};
  }
  // Extract embedded content only in the icon reader utility. The shell
  // factory can supply an existing cache entry without extracting the icon.
  HBITMAP handle = nullptr;
  if (FAILED(factory->GetImage(
          {pixels, pixels}, SIIGBF_ICONONLY | SIIGBF_INCACHEONLY, &handle))) {
    return {};
  }
  base::win::ScopedGDIObject<HBITMAP> owned(handle);
  DIBSECTION dib{};
  constexpr int kDibSize = sizeof(DIBSECTION);
  if (::GetObjectW(handle, kDibSize, &dib) != kDibSize ||
      dib.dsBm.bmBitsPixel != 32 || !dib.dsBm.bmBits ||
      dib.dsBm.bmWidth != pixels || dib.dsBm.bmHeight != pixels ||
      dib.dsBm.bmWidthBytes < pixels * 4) {
    return {};
  }
  SkBitmap bitmap;
  if (!bitmap.tryAllocPixels(SkImageInfo::MakeN32Premul(pixels, pixels))) {
    return {};
  }
  const auto* source = static_cast<const uint8_t*>(dib.dsBm.bmBits);
  for (int y = 0; y < pixels; ++y) {
    const int row = dib.dsBmih.biHeight < 0 ? y : pixels - 1 - y;
    std::memcpy(bitmap.getAddr32(0, y), source + row * dib.dsBm.bmWidthBytes,
                bitmap.rowBytes());
  }
  return bitmap;
}

gfx::Image LoadDownloadIcon(const base::FilePath& path, int pixels) {
  if (auto cached = CachedFileIcon(path, pixels); !cached.drawsNothing()) {
    return ResizeDownloadIcon(cached, pixels);
  }
  SHFILEINFOW lookup{};
  if (!::SHGetFileInfoW(path.BaseName().value().c_str(), FILE_ATTRIBUTE_NORMAL,
                        &lookup, sizeof(lookup),
                        SHGFI_SYSICONINDEX | SHGFI_USEFILEATTRIBUTES)) {
    return {};
  }
  for (const int size : {SHIL_JUMBO, SHIL_EXTRALARGE}) {
    Microsoft::WRL::ComPtr<IImageList> images;
    HICON handle = nullptr;
    if (SUCCEEDED(::SHGetImageList(size, IID_PPV_ARGS(&images))) &&
        SUCCEEDED(images->GetIcon(lookup.iIcon, ILD_TRANSPARENT, &handle))) {
      base::win::ScopedGDIObject<HICON> owned(handle);
      const auto bitmap = IconUtil::CreateSkBitmapFromHICON(owned.get());
      // The jumbo list can contain a small icon padded to the full canvas.
      // Try the extra-large list before shrinking that padding into the row.
      if (size == SHIL_JUMBO && !bitmap.drawsNothing()) {
        int left = bitmap.width();
        int right = -1;
        for (int y = 0; y < bitmap.height(); ++y) {
          for (int x = 0; x < bitmap.width(); ++x) {
            if (SkColorGetA(bitmap.getColor(x, y))) {
              left = std::min(left, x);
              right = std::max(right, x);
            }
          }
        }
        if ((right - left + 1) * 2 < bitmap.width()) {
          continue;
        }
      }
      if (auto result = ResizeDownloadIcon(bitmap, pixels); !result.IsEmpty()) {
        return result;
      }
    }
  }
  return {};
}

void RecycleDownloadFile(const base::FilePath& path) {
  if (!IsDownloadFile(path)) {
    return;
  }
  Microsoft::WRL::ComPtr<IFileOperation> operation;
  Microsoft::WRL::ComPtr<IShellItem> item;
  if (FAILED(::CoCreateInstance(CLSID_FileOperation, nullptr,
                                CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&operation))) ||
      FAILED(::SHCreateItemFromParsingName(path.value().c_str(), nullptr,
                                           IID_PPV_ARGS(&item))) ||
      FAILED(operation->SetOperationFlags(FOFX_RECYCLEONDELETE | FOF_ALLOWUNDO |
                                          FOF_SILENT | FOF_NOERRORUI |
                                          FOFX_EARLYFAILURE)) ||
      FAILED(operation->DeleteItem(item.Get(), nullptr))) {
    return;
  }
  std::ignore = operation->PerformOperations();
}

KrStr Borrow(std::string_view text) {
  return {text.data(), text.size()};
}

class DownloadContext final : public DownloadUiContextMenu {
 public:
  DownloadContext(base::WeakPtr<DownloadUIModel> model,
                  base::RepeatingClosure recycle)
      : DownloadUiContextMenu(model), recycle_(std::move(recycle)) {}
  using DownloadUiContextMenu::GetMenuModel;

  bool IsCommandIdEnabled(int command) const override {
    return command == kRecycleDownload
               ? !!recycle_
               : DownloadUiContextMenu::IsCommandIdEnabled(command);
  }
  bool IsCommandIdVisible(int command) const override {
    return command == kRecycleDownload
               ? !!recycle_
               : DownloadUiContextMenu::IsCommandIdVisible(command);
  }
  bool IsCommandIdChecked(int command) const override {
    return command != kRecycleDownload &&
           DownloadUiContextMenu::IsCommandIdChecked(command);
  }
  void ExecuteCommand(int command, int flags) override {
    if (command == kRecycleDownload) {
      if (recycle_) {
        recycle_.Run();
      }
      return;
    }
    DownloadUiContextMenu::ExecuteCommand(command, flags);
  }
  bool CanRecycle() const { return !!recycle_; }
  void DownloadDestroyed() {
    recycle_.Reset();
    OnDownloadDestroyed();
  }

 private:
  base::RepeatingClosure recycle_;
};
// The options and command delegate are the real download context menu. Only
// the small menu structure is copied so ownership fits the native transport.
class OwnedDownloadMenu final : public ui::SimpleMenuModel,
                                public DownloadUIModel::Delegate {
 public:
  static std::unique_ptr<OwnedDownloadMenu> Create(
      download::DownloadItem& item,
      base::RepeatingClosure recycle) {
    auto model = std::make_unique<DownloadItemModel>(&item);
    auto context = std::make_unique<DownloadContext>(model->GetWeakPtr(),
                                                     std::move(recycle));
    if (!context->GetMenuModel())
      return nullptr;
    return std::unique_ptr<OwnedDownloadMenu>(
        new OwnedDownloadMenu(std::move(model), std::move(context)));
  }

 private:
  OwnedDownloadMenu(std::unique_ptr<DownloadItemModel> model,
                    std::unique_ptr<DownloadContext> context)
      : ui::SimpleMenuModel(context.get()),
        model_(std::move(model)),
        context_(std::move(context)) {
    model_->SetDelegate(this);
    Copy(*this, *context_->GetMenuModel());
    if (context_->CanRecycle()) {
      AddItem(kRecycleDownload, u"Move to Recycle Bin");
    }
  }
  void OnDownloadDestroyed(const ContentId&) override {
    context_->DownloadDestroyed();
  }
  void Copy(ui::SimpleMenuModel& output, ui::MenuModel& source) {
    for (size_t i = 0; i < source.GetItemCount(); ++i) {
      const auto command = source.GetCommandIdAt(i);
      const auto label = source.GetLabelAt(i);
      switch (source.GetTypeAt(i)) {
        case ui::MenuModel::TYPE_SEPARATOR:
          output.AddSeparator(ui::NORMAL_SEPARATOR);
          break;
        case ui::MenuModel::TYPE_CHECK:
          output.AddCheckItem(command, label);
          break;
        case ui::MenuModel::TYPE_RADIO:
          output.AddRadioItem(command, label, source.GetGroupIdAt(i));
          break;
        case ui::MenuModel::TYPE_SUBMENU:
        case ui::MenuModel::TYPE_ACTIONABLE_SUBMENU: {
          auto child = std::make_unique<ui::SimpleMenuModel>(context_.get());
          Copy(*child, *source.GetSubmenuModelAt(i));
          output.AddSubMenu(command, label, child.get());
          children_.push_back(std::move(child));
          break;
        }
        default:
          output.AddItem(command, label);
          break;
      }
    }
  }
  std::unique_ptr<DownloadItemModel> model_;
  std::unique_ptr<DownloadContext> context_;
  std::vector<std::unique_ptr<ui::SimpleMenuModel>> children_;
};
}  // namespace
SidebarDownloads::SidebarDownloads(BrowserWindowInterface& browser,
                                   WindowSession& session,
                                   NativeImages& images)
    : browser_(browser), session_(session), images_(images) {}
SidebarDownloads::~SidebarDownloads() {
  ClearIcons();
}
void SidebarDownloads::Initialize() {
  const auto* api = session_->api();
  if (!api || !KR_HAS_SLOT(api, KrShellUI, upsert_download) ||
      !api->upsert_download || !KR_HAS_SLOT(api, KrShellUI, remove_download) ||
      !api->remove_download)
    return;
  auto* manager = browser_->GetProfile()->GetDownloadManager();
  manager_.Observe(manager);
  content::DownloadManager::DownloadVector downloads;
  if (!IsQuickWindow(*browser_)) {
    manager->GetAllDownloads(&downloads);
    for (const auto& item : downloads) {
      Track(*item);
    }
  }
  manager->CheckForHistoryFilesRemoval();
  initialized_ = manager->IsManagerInitialized();
  if (initialized_)
    PublishAll();
}
void SidebarDownloads::Dismiss(KrDownloadId id) {
  if (auto* item = Find(id)) {
    Remove(*item);
  }
}

void SidebarDownloads::SetLibraryChanged(base::RepeatingClosure callback) {
  library_changed_ = std::move(callback);
}
void SidebarDownloads::Track(download::DownloadItem& item) {
  items_[item.GetId()] = &item;
  if (!observations_.IsObservingSource(&item))
    observations_.AddObservation(&item);
}
void SidebarDownloads::OnDownloadCreated(content::DownloadManager*,
                                         download::DownloadItem* item) {
  if (IsQuickWindow(*browser_)) {
    auto* contents = content::DownloadItemUtils::GetWebContents(item);
    if (!contents || browser_->GetTabStripModel()->GetIndexOfWebContents(
                         contents) == TabStripModel::kNoTab) {
      return;
    }
  }
  Track(*item);
  if (initialized_ && item->GetState() == download::DownloadItem::IN_PROGRESS)
    started_.insert(item->GetId());
  Schedule(item->GetId());
}
void SidebarDownloads::OnManagerInitialized() {
  initialized_ = true;
  CheckForHistoryFilesRemoval();
  PublishAll();
}

void SidebarDownloads::CheckForHistoryFilesRemoval() {
  if (manager_.IsObserving() && session_->api()) {
    manager_.GetSource()->CheckForHistoryFilesRemoval();
  }
}
void SidebarDownloads::ClearFinished() {
  std::vector<uint32_t> ids;
  for (const auto& [id, item] : items_) {
    const auto state = item->GetState();
    if (!item->IsDangerous() && !item->IsInsecure() &&
        (state == download::DownloadItem::COMPLETE ||
         state == download::DownloadItem::CANCELLED ||
         (state == download::DownloadItem::INTERRUPTED &&
          !item->CanResume()))) {
      ids.push_back(id);
    }
  }
  for (uint32_t id : ids) {
    if (auto* item = Find(id)) {
      item->Remove();
    }
  }
}

void SidebarDownloads::ManagerGoingDown(content::DownloadManager*) {
  observations_.RemoveAllObservations();
  if (const auto* api = session_->api();
      api && KR_HAS_SLOT(api, KrShellUI, remove_download) &&
      api->remove_download) {
    for (const auto id : published_)
      api->remove_download(api->self, id);
  }
  published_.clear();
  ClearIcons();
  items_.clear();
  dirty_.clear();
  completed_media_.clear();
  library_dirty_ = true;
  manager_.Reset();
  initialized_ = false;
  NotifyLibraryChanged();
}
void SidebarDownloads::OnDownloadUpdated(download::DownloadItem* item) {
  Schedule(item->GetId());
}
void SidebarDownloads::OnDownloadRemoved(download::DownloadItem* item) {
  Remove(*item);
}
void SidebarDownloads::OnDownloadDestroyed(download::DownloadItem* item) {
  Remove(*item);
}
void SidebarDownloads::Remove(download::DownloadItem& item) {
  const auto id = item.GetId();
  if (observations_.IsObservingSource(&item))
    observations_.RemoveObservation(&item);
  items_.erase(id);
  dirty_.erase(id);
  started_.erase(id);
  if (published_.erase(id)) {
    if (const auto* api = session_->api();
        api && KR_HAS_SLOT(api, KrShellUI, remove_download) &&
        api->remove_download)
      api->remove_download(api->self, id);
  }
  if (const auto icon = row_icons_.find(id); icon != row_icons_.end()) {
    ReleaseIcon(id, icon->second);
    row_icons_.erase(icon);
  }
  if (completed_media_.erase(id))
    library_dirty_ = true;
  NotifyLibraryChanged();
}
void SidebarDownloads::Schedule(uint32_t id) {
  dirty_.insert(id);
  if (!initialized_ || scheduled_)
    return;
  scheduled_ = true;
  std::ignore = session_->Defer(
      base::BindOnce(&SidebarDownloads::Flush, weak_factory_.GetWeakPtr()));
}
void SidebarDownloads::Flush() {
  scheduled_ = false;
  for (const auto id : dirty_) {
    if (auto* item = Find(id))
      Publish(*item);
  }
  dirty_.clear();
  NotifyLibraryChanged();
}
void SidebarDownloads::PublishAll() {
  std::vector<download::DownloadItem*> order;
  order.reserve(items_.size());
  for (const auto& [id, item] : items_)
    order.push_back(item);
  std::ranges::sort(order, [](const auto* a, const auto* b) {
    return a->GetStartTime() < b->GetStartTime();
  });
  for (auto* item : order)
    Publish(*item);
  dirty_.clear();
  NotifyLibraryChanged();
}
void SidebarDownloads::NotifyLibraryChanged() {
  if (!library_dirty_)
    return;
  library_dirty_ = false;
  if (library_changed_)
    library_changed_.Run();
}
void SidebarDownloads::Publish(download::DownloadItem& item) {
  const auto* api = session_->api();
  if (!api || !KR_HAS_SLOT(api, KrShellUI, upsert_download) ||
      !api->upsert_download)
    return;
  DownloadItemModel model(&item);
  const auto mime = item.GetMimeType();
  const bool complete_media =
      item.GetState() == download::DownloadItem::COMPLETE &&
      !item.GetFileExternallyRemoved() &&
      (mime.starts_with("image/") || mime.starts_with("video/"));
  if (complete_media || completed_media_.contains(item.GetId()))
    library_dirty_ = true;
  if (complete_media)
    completed_media_.insert(item.GetId());
  else
    completed_media_.erase(item.GetId());
  if (item.GetState() == download::DownloadItem::COMPLETE &&
      item.GetFileExternallyRemoved()) {
    if (published_.erase(item.GetId()) &&
        KR_HAS_SLOT(api, KrShellUI, remove_download) && api->remove_download)
      api->remove_download(api->self, item.GetId());
    if (const auto icon = row_icons_.find(item.GetId());
        icon != row_icons_.end()) {
      ReleaseIcon(item.GetId(), icon->second);
      row_icons_.erase(icon);
    }
    started_.erase(item.GetId());
    return;
  }
  const auto name = item.GetFileNameToReportUser().AsUTF8Unsafe();
  const auto status = base::UTF16ToUTF8(
      IsQuickWindow(*browser_) &&
              item.GetState() == download::DownloadItem::COMPLETE &&
              item.GetURL().has_host()
          ? l10n_util::GetStringFUTF16(IDS_KRYPTON_QUICK_DOWNLOAD_SOURCE,
                                       base::UTF8ToUTF16(item.GetURL().host()))
          : model.GetStatusText());
  uint32_t state = KR_DOWNLOAD_IN_PROGRESS;
  switch (item.GetState()) {
    case download::DownloadItem::IN_PROGRESS:
      state = item.IsPaused() ? KR_DOWNLOAD_PAUSED : KR_DOWNLOAD_IN_PROGRESS;
      break;
    case download::DownloadItem::COMPLETE:
      state = KR_DOWNLOAD_COMPLETE;
      break;
    case download::DownloadItem::CANCELLED:
      state = KR_DOWNLOAD_CANCELLED;
      break;
    case download::DownloadItem::INTERRUPTED:
      state = item.CanResume() ? KR_DOWNLOAD_PAUSED : KR_DOWNLOAD_FAILED;
      break;
    default:
      return;
  }
  const int percent = item.PercentComplete();
  uint32_t flags = percent >= 0 ? KR_DOWNLOAD_PROGRESS_KNOWN : 0;
  if (started_.erase(item.GetId()) && browser_->GetWindow()->IsActive())
    flags |= KR_DOWNLOAD_STARTED;
  if (item.GetState() == download::DownloadItem::COMPLETE &&
      !item.GetFileExternallyRemoved())
    flags |= KR_DOWNLOAD_FILE_EXISTS;
  if (item.GetOpenWhenComplete())
    flags |= KR_DOWNLOAD_OPEN_WHEN_DONE;
  if (item.IsDangerous() || item.IsInsecure())
    flags |= KR_DOWNLOAD_BLOCKED;
  const auto& target = item.GetTargetFilePath();
  std::string file_path;
  if (HasCompletedFile(&item) && !(flags & KR_DOWNLOAD_BLOCKED) &&
      target.IsAbsolute()) {
    file_path = target.AsUTF8Unsafe();
  }
  std::optional<IconKey> previous_icon;
  const KrImageId icon = DownloadIcon(item, previous_icon);
  const KrDownload value{
      sizeof(KrDownload),
      item.GetId(),
      state,
      flags,
      static_cast<float>(std::clamp(percent, 0, 100)) / 100.f,
      Borrow(name),
      Borrow(status),
      icon,
      Borrow(file_path),
      FileGroup(item),
      item.GetStartTime().is_null()
          ? 0
          : item.GetStartTime().InMillisecondsSinceUnixEpoch(),
      Borrow(item.GetOriginalUrl().host())};
  api->upsert_download(api->self, &value);
  if (previous_icon) {
    ReleaseIcon(item.GetId(), *previous_icon);
  }
  published_.insert(item.GetId());
}

void SidebarDownloads::UpdateImageScale(float scale) {
  if (scale == image_scale_) {
    return;
  }
  image_scale_ = scale;
  for (const auto& [id, item] : items_) {
    Schedule(id);
  }
}

KrImageId SidebarDownloads::DownloadIcon(const download::DownloadItem& item,
                                         std::optional<IconKey>& previous) {
  const auto id = item.GetId();
  const auto& path = item.GetTargetFilePath();
  const auto old = row_icons_.find(id);
  if (path.empty()) {
    if (old != row_icons_.end()) {
      previous = old->second;
      row_icons_.erase(old);
    }
    return 0;
  }
  auto extension = path.Extension();
  std::ranges::transform(extension, extension.begin(),
                         [](wchar_t ch) { return base::ToLowerASCII(ch); });
  const bool embedded =
      extension == L".exe" || extension == L".dll" || extension == L".ico";
  const bool use_path =
      HasCompletedFile(&item) && (embedded || extension == L".lnk");
  const int pixels =
      static_cast<int>(std::ceil(kDownloadIconDip * image_scale_));
  IconKey key{use_path ? path.value() : extension, pixels};
  if (old != row_icons_.end() && old->second == key) {
    return icon_groups_.at(key).image;
  }
  if (old != row_icons_.end()) {
    previous = old->second;
  }
  row_icons_.insert_or_assign(id, key);
  auto [group, inserted] = icon_groups_.try_emplace(key);
  group->second.users.insert(id);
  if (inserted) {
    const auto request = ++icon_request_;
    group->second.request = request;
    if (use_path && embedded) {
      g_browser_process->icon_manager()->LoadIcon(
          path, IconLoader::LARGE, image_scale_,
          base::BindOnce(&SidebarDownloads::OnEmbeddedIcon,
                         weak_factory_.GetWeakPtr(), key, request, path,
                         image_scale_),
          &icon_tasks_);
    } else {
      LoadShellIcon(key, request, path);
    }
  }
  return group->second.image;
}

void SidebarDownloads::LoadShellIcon(IconKey key,
                                     uint64_t request,
                                     base::FilePath path) {
  if (!icon_runner_) {
    icon_runner_ = base::ThreadPool::CreateCOMSTATaskRunner(
        {base::MayBlock(), base::TaskPriority::USER_VISIBLE});
  }
  icon_runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&LoadDownloadIcon, std::move(path), key.second),
      base::BindOnce(&SidebarDownloads::OnIconLoaded,
                     weak_factory_.GetWeakPtr(), key, request));
}

void SidebarDownloads::OnEmbeddedIcon(IconKey key,
                                      uint64_t request,
                                      base::FilePath path,
                                      float scale,
                                      gfx::Image image) {
  const auto group = icon_groups_.find(key);
  if (group == icon_groups_.end() || group->second.request != request) {
    return;
  }
  if (!image.IsEmpty()) {
    const auto& bitmap =
        image.AsImageSkia().GetRepresentation(scale).GetBitmap();
    if (bitmap.width() >= key.second && bitmap.height() >= key.second) {
      // This raster is already large enough. Retain its native resolution.
      OnIconLoaded(key, request,
                   gfx::Image(gfx::ImageSkia(gfx::ImageSkiaRep(bitmap, 1.0f))));
      return;
    }
  }
  LoadShellIcon(std::move(key), request, std::move(path));
}

void SidebarDownloads::OnIconLoaded(IconKey key,
                                    uint64_t request,
                                    gfx::Image image) {
  const auto group = icon_groups_.find(key);
  if (group == icon_groups_.end() || group->second.request != request ||
      image.IsEmpty()) {
    return;
  }
  group->second.raster = std::move(image);
  group->second.image =
      images_
          ->Acquire(ui::ImageModel::FromImage(group->second.raster), nullptr,
                    1.0f)
          .value_or(0);
  for (const auto id : group->second.users) {
    Schedule(id);
  }
}

void SidebarDownloads::ReleaseIcon(uint32_t id, const IconKey& key) {
  const auto group = icon_groups_.find(key);
  if (group != icon_groups_.end() && group->second.users.erase(id) &&
      group->second.users.empty()) {
    images_->Release(group->second.image);
    icon_groups_.erase(group);
  }
}

void SidebarDownloads::ClearIcons() {
  icon_tasks_.TryCancelAll();
  for (const auto& [key, icon] : icon_groups_) {
    images_->Release(icon.image);
  }
  icon_groups_.clear();
  row_icons_.clear();
}
download::DownloadItem* SidebarDownloads::Find(uint64_t id) const {
  if (id > std::numeric_limits<uint32_t>::max())
    return nullptr;
  const auto it = items_.find(static_cast<uint32_t>(id));
  return it == items_.end() ? nullptr : it->second.get();
}
void SidebarDownloads::Command(uint64_t id, uint32_t command) {
  auto* item = Find(id);
  if (!item)
    return;
  const auto state = item->GetState();
  if (state == download::DownloadItem::COMPLETE &&
      (command == KR_DOWNLOAD_OPEN || command == KR_DOWNLOAD_SHOW_IN_FOLDER)) {
    CheckForHistoryFilesRemoval();
  }
  switch (command) {
    case KR_DOWNLOAD_CANCEL:
      item->Cancel(true);
      break;
    case KR_DOWNLOAD_REMOVE:
      if (state == download::DownloadItem::CANCELLED ||
          (state == download::DownloadItem::INTERRUPTED &&
           !item->CanResume()) ||
          (state == download::DownloadItem::COMPLETE &&
           item->GetFileExternallyRemoved())) {
        item->Remove();
      }
      return;
    case KR_DOWNLOAD_SHOW_IN_FOLDER:
      if (state == download::DownloadItem::COMPLETE &&
          !item->GetFileExternallyRemoved()) {
        item->ShowDownloadInShell();
      }
      break;
    case KR_DOWNLOAD_OPEN:
      if (item->IsDangerous() || item->IsInsecure()) {
        // Keep the browser's existing warning/confirmation flow authoritative.
        chrome::ShowDownloads(&*browser_);
      } else if (state == download::DownloadItem::COMPLETE) {
        if (!item->GetFileExternallyRemoved() && item->CanOpenDownload())
          item->OpenDownload();
      } else if (state == download::DownloadItem::IN_PROGRESS) {
        if (item->IsPaused()) {
          if (item->CanResume())
            item->Resume(true);
        } else {
          item->SetOpenWhenComplete(!item->GetOpenWhenComplete());
        }
      } else if (item->CanResume()) {
        item->Resume(true);
      } else if (item->GetOriginalUrl().is_valid()) {
        NavigateParams params(browser_->GetProfile(), item->GetOriginalUrl(),
                              ui::PAGE_TRANSITION_LINK);
        params.disposition = WindowOpenDisposition::kNewForegroundTab;
        Navigate(&params);
      }
      break;
    default:
      break;
  }
}
std::unique_ptr<ui::MenuModel> SidebarDownloads::CreateMenu(uint64_t id) {
  auto* item = Find(id);
  if (!item) {
    return nullptr;
  }
  base::RepeatingClosure recycle;
  if (HasCompletedFile(item)) {
    recycle = base::BindRepeating(&SidebarDownloads::Recycle,
                                  weak_factory_.GetWeakPtr(), id);
  }
  return OwnedDownloadMenu::Create(*item, std::move(recycle));
}

void SidebarDownloads::Recycle(uint64_t id) {
  auto* item = Find(id);
  if (!HasCompletedFile(item)) {
    return;
  }
  base::ThreadPool::CreateCOMSTATaskRunner(
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE})
      ->PostTaskAndReply(
          FROM_HERE,
          base::BindOnce(&RecycleDownloadFile, item->GetTargetFilePath()),
          base::BindOnce(&SidebarDownloads::CheckForHistoryFilesRemoval,
                         weak_factory_.GetWeakPtr()));
}

}  // namespace krypton_ui
