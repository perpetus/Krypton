// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/browser/ui/krypton_ui/library_media.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "base/containers/flat_set.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/platform_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/krypton_ui/browser_adapter.h"
#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi.h"
#include "chrome/browser/ui/krypton_ui/layout_prefs.h"
#include "chrome/browser/ui/krypton_ui/library_player.h"
#include "chrome/browser/ui/krypton_ui/window_session.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/file_info.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/menus/simple_menu_model.h"

namespace krypton_ui {
namespace {

// What the Library's media ids begin with. Boosts and routes have their own.
constexpr int kIdTagShift = 60;
constexpr KrLibraryItemId kIdTag = 0xa;

// More than a tall display shows at once.
constexpr size_t kMaxItemsInView = 600;
constexpr int kMaxItemPixels = 1024;
constexpr int kMaxPreviewPixels = 8192;
// Longer than the Library takes to close.
constexpr base::TimeDelta kReleaseDelay = base::Seconds(2);

// For an interface that doesn't ask for pictures.
constexpr size_t kUnaskedPictures = 60;
constexpr int kUnaskedPixels = 192;

KrStr Borrow(std::string_view text) {
  return {text.data(), text.size()};
}

bool Usable(const KrRect& rect) {
  return std::isfinite(rect.x) && std::isfinite(rect.y) &&
         std::isfinite(rect.width) && std::isfinite(rect.height) &&
         rect.width > 0 && rect.height > 0;
}

}  // namespace

LibraryMediaView::LibraryMediaView() = default;
LibraryMediaView::LibraryMediaView(LibraryMediaView&&) = default;
LibraryMediaView& LibraryMediaView::operator=(LibraryMediaView&&) = default;
LibraryMediaView::~LibraryMediaView() = default;

std::optional<LibraryMediaView> LibraryMediaView::Copy(
    const KrLibraryMediaView* view) {
  if (!view || !KR_HAS_FIELD(view, KrLibraryMediaView, player_owner) ||
      (view->item_count && !view->items) ||
      view->item_count > kMaxItemsInView) {
    return std::nullopt;
  }
  LibraryMediaView copy;
  // SAFETY: the interface lends `item_count` ids for the length of the call.
  const auto items = UNSAFE_BUFFERS(base::span(view->items, view->item_count));
  copy.items.assign(items.begin(), items.end());
  copy.item_pixels = std::clamp(view->item_pixels, 1, kMaxItemPixels);
  copy.preview = view->preview;
  copy.preview_box =
      gfx::Size(std::clamp(view->preview_width, 1, kMaxPreviewPixels),
                std::clamp(view->preview_height, 1, kMaxPreviewPixels));
  if (Usable(view->player) && view->player_owner) {
    copy.player = gfx::RectF(view->player.x, view->player.y, view->player.width,
                             view->player.height);
    copy.player_radius =
        std::isfinite(view->player_radius) ? view->player_radius : 0;
    copy.player_owner = reinterpret_cast<uintptr_t>(view->player_owner);
  }
  return copy;
}

class LibraryMedia::ItemMenu final : public ui::SimpleMenuModel,
                                     public ui::SimpleMenuModel::Delegate {
 public:
  ItemMenu(base::WeakPtr<LibraryMedia> media, KrLibraryItemId item)
      : ui::SimpleMenuModel(this), media_(std::move(media)), item_(item) {
    AddItem(KR_LIBRARY_OPEN, u"Open");
    AddItem(KR_LIBRARY_SHOW_IN_FOLDER, u"Show in folder");
    AddSeparator(ui::NORMAL_SEPARATOR);
    AddItem(KR_LIBRARY_COPY_FILE, u"Copy");
  }

  void ExecuteCommand(int command, int) override {
    if (media_) {
      media_->Command(item_, static_cast<uint32_t>(command));
    }
  }

 private:
  const base::WeakPtr<LibraryMedia> media_;
  const KrLibraryItemId item_;
};

class LibraryMedia::SectionMenu final : public ui::SimpleMenuModel,
                                        public ui::SimpleMenuModel::Delegate {
 public:
  explicit SectionMenu(base::WeakPtr<LibraryMedia> media)
      : ui::SimpleMenuModel(this), media_(std::move(media)) {
    AddItem(KR_LIBRARY_DISABLE, u"Turn off Media");
  }

  void ExecuteCommand(int command, int) override {
    if (media_) {
      media_->Command(0, static_cast<uint32_t>(command));
    }
  }

 private:
  const base::WeakPtr<LibraryMedia> media_;
};

LibraryMedia::LibraryMedia(BrowserWindowInterface& browser,
                           WindowSession& session,
                           NativeImages& images)
    : browser_(browser),
      session_(session),
      pictures_(images,
                base::BindRepeating(&LibraryMedia::PictureChanged,
                                    base::Unretained(this)),
                base::BindRepeating(&LibraryMedia::PreviewReady,
                                    base::Unretained(this))) {}

LibraryMedia::~LibraryMedia() = default;

// static
bool LibraryMedia::Owns(KrLibraryItemId item) {
  return item >> kIdTagShift == kIdTag;
}

void LibraryMedia::Initialize() {
  prefs_.Init(profile().GetPrefs());
  prefs_.Add(kLibraryMediaEnabledPref,
             base::BindRepeating(&LibraryMedia::ChoiceChanged,
                                 base::Unretained(this)));
  PublishSection();
}

void LibraryMedia::SetVisible(bool visible) {
  if (visible == visible_) {
    return;
  }
  visible_ = visible;
  if (visible) {
    release_.Stop();
    UpdatePictures();
    Scan();
    return;
  }
  view_ = LibraryMediaView();
  UpdatePlayer();
  release_.Start(FROM_HERE, kReleaseDelay, this,
                 &LibraryMedia::ReleasePictures);
}

void LibraryMedia::ReleasePictures() {
  // The rows stay for the next time; only their pictures take much memory.
  std::vector<base::FilePath> shown;
  for (const auto& [path, row] : rows_) {
    if (row.picture.image) {
      shown.push_back(path);
    }
  }
  // The interface lets go of the pictures before they are released.
  for (const auto& path : shown) {
    auto& row = rows_.at(path);
    row.picture = {};
    resend_ |= !Send(row);
  }
  previewed_ = 0;
  pictures_.Clear();
}

void LibraryMedia::DownloadsChanged() {
  Scan();
}

void LibraryMedia::SetView(LibraryMediaView view) {
  if (!visible_ || !Enabled()) {
    return;
  }
  view_ = std::move(view);
  UpdatePictures();
  UpdatePlayer();
}

void LibraryMedia::SetScale(float scale) {
  if (scale == scale_) {
    return;
  }
  scale_ = scale;
  if (visible_ && !AsksForPictures()) {
    UpdatePictures();
  }
}

void LibraryMedia::Command(KrLibraryItemId item, uint32_t command) {
  if (!item) {
    if (command == KR_LIBRARY_ENABLE || command == KR_LIBRARY_DISABLE) {
      profile().GetPrefs()->SetBoolean(kLibraryMediaEnabledPref,
                                       command == KR_LIBRARY_ENABLE);
    }
    return;
  }
  const auto* row = Find(item);
  if (!row || !Enabled()) {
    return;
  }
  const base::FilePath path = row->file.path;
  switch (command) {
    case KR_LIBRARY_OPEN:
      platform_util::OpenItem(&profile(), path, platform_util::OPEN_FILE,
                              base::DoNothing());
      break;
    case KR_LIBRARY_SHOW_IN_FOLDER:
      platform_util::ShowItemInFolder(&profile(), path);
      break;
    case KR_LIBRARY_COPY_FILE:
      ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
          .WriteFilenames(
              ui::FileInfosToURIList({ui::FileInfo(path, base::FilePath())}));
      break;
    default:
      break;
  }
}

std::unique_ptr<ui::MenuModel> LibraryMedia::CreateMenu(KrLibraryItemId item) {
  if (!Enabled()) {
    return nullptr;
  }
  if (!item) {
    return std::make_unique<SectionMenu>(weak_factory_.GetWeakPtr());
  }
  return Find(item)
             ? std::make_unique<ItemMenu>(weak_factory_.GetWeakPtr(), item)
             : nullptr;
}

const KrShellUI* LibraryMedia::Api() const {
  const auto* api = session_->api();
  return api && KR_HAS_SLOT(api, KrShellUI, upsert_library_item) &&
                 api->upsert_library_item &&
                 KR_HAS_SLOT(api, KrShellUI, remove_library_item) &&
                 api->remove_library_item &&
                 KR_HAS_SLOT(api, KrShellUI, set_library_section) &&
                 api->set_library_section
             ? api
             : nullptr;
}

Profile& LibraryMedia::profile() const {
  return *browser_->GetProfile();
}

bool LibraryMedia::Enabled() const {
  return profile().GetPrefs()->GetBoolean(kLibraryMediaEnabledPref);
}

bool LibraryMedia::AsksForPictures() const {
  const auto* api = Api();
  return api && KR_HAS_SLOT(api, KrShellUI, set_library_media_preview) &&
         api->set_library_media_preview;
}

void LibraryMedia::ChoiceChanged() {
  if (Enabled()) {
    Scan();
  } else {
    Clear();
  }
  PublishSection();
}

void LibraryMedia::PublishSection() {
  if (const auto* api = Api()) {
    const bool enabled = Enabled();
    const KrLibrarySectionState state{
        sizeof(state), KR_LIBRARY_MEDIA,
        (enabled ? KR_LIBRARY_SECTION_ENABLED : 0u) |
            (enabled && scanning_ && rows_.empty() ? KR_LIBRARY_SECTION_LOADING
                                                   : 0u)};
    api->set_library_section(api->self, &state);
  }
}

void LibraryMedia::Scan() {
  if (!visible_ || !Enabled() || !Api()) {
    return;
  }
  if (scanning_) {
    scan_again_ = true;
    return;
  }
  scanning_ = true;
  PublishSection();
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(
          &FindMediaFiles,
          DownloadPrefs::FromBrowserContext(&profile())->DownloadPath()),
      base::BindOnce(&LibraryMedia::ScanFinished, weak_factory_.GetWeakPtr()));
}

void LibraryMedia::ScanFinished(std::vector<MediaFile> files) {
  scanning_ = false;
  if (std::exchange(scan_again_, false)) {
    Scan();
  }
  if (Enabled()) {
    Publish(std::move(files));
  }
  PublishSection();
}

void LibraryMedia::Publish(std::vector<MediaFile> files) {
  const auto* api = Api();
  if (!api) {
    return;
  }
  base::flat_set<base::FilePath> live;
  for (const auto& file : files) {
    live.insert(file.path);
  }
  for (auto it = rows_.begin(); it != rows_.end();) {
    if (live.contains(it->first)) {
      ++it;
      continue;
    }
    api->remove_library_item(api->self, it->second.id);
    std::erase(order_, it->second.id);
    it = rows_.erase(it);
  }

  std::vector<Row> next;
  std::vector<KrLibraryItemId> known;
  next.reserve(files.size());
  for (auto& file : files) {
    const auto row = rows_.find(file.path);
    if (row != rows_.end()) {
      known.push_back(row->second.id);
    }
    const auto picture = pictures_.Find(file);
    next.push_back({row != rows_.end() ? row->second.id
                                       : (kIdTag << kIdTagShift) | next_id_++,
                    std::move(file), picture});
  }
  const bool send_all = std::exchange(resend_, false) || known != order_;
  order_.clear();
  std::ranges::transform(next, std::back_inserter(order_), &Row::id);

  // A new row goes before one that's already there, so from the last.
  KrLibraryItemId before = 0;
  for (auto& row : base::Reversed(next)) {
    row.before = before;
    before = row.id;
    auto& published = rows_[row.file.path];
    if (send_all || published.id != row.id || published.file != row.file ||
        published.picture.image != row.picture.image) {
      resend_ |= !Send(row);
    }
    published = std::move(row);
  }
  UpdatePictures();
  UpdatePlayer();
}

void LibraryMedia::Clear() {
  release_.Stop();
  scan_again_ = false;
  order_.clear();
  view_ = LibraryMediaView();
  previewed_ = 0;
  UpdatePlayer();
  if (const auto* api = Api()) {
    for (const auto& [path, row] : rows_) {
      api->remove_library_item(api->self, row.id);
    }
  }
  rows_.clear();
  pictures_.Clear();
}

void LibraryMedia::UpdatePictures() {
  if (!visible_) {
    return;
  }
  std::vector<MediaFile> files;
  if (AsksForPictures()) {
    for (const auto id : view_.items) {
      if (const auto* row = Find(id)) {
        files.push_back(row->file);
      }
    }
  } else {
    for (const auto id : order_) {
      if (files.size() == kUnaskedPictures) {
        break;
      }
      files.push_back(Find(id)->file);
    }
  }
  const int pixels = AsksForPictures()
                         ? view_.item_pixels
                         : static_cast<int>(kUnaskedPixels * scale_);
  if (!files.empty()) {
    pictures_.Show(std::move(files), pixels, scale_);
  }

  const auto* preview = Find(view_.preview);
  const KrLibraryItemId item = preview ? preview->id : 0;
  if (item == previewed_ && (!item || view_.preview_box == previewed_box_)) {
    return;
  }
  previewed_ = item;
  previewed_box_ = view_.preview_box;
  if (preview) {
    pictures_.ShowPreview(preview->file, previewed_box_);
  } else {
    pictures_.HidePreview();
  }
}

void LibraryMedia::UpdatePlayer() {
  const auto* row = Find(view_.preview);
  auto* view = BrowserView::GetBrowserViewForBrowser(&*browser_);
  auto* frame =
      view && view->krypton_ui() ? view->krypton_ui()->FrameWidget() : nullptr;
  if (!row || !row->file.plays || view_.player.IsEmpty() || !frame) {
    player_.reset();
    played_ = 0;
    return;
  }
  if (played_ != row->id) {
    // Stays unset for a video whose window couldn't be made, too.
    played_ = row->id;
    player_ = LibraryPlayer::Create(*frame,
                                    reinterpret_cast<void*>(view_.player_owner),
                                    profile(), row->file.path);
  }
  if (player_) {
    player_->Place(view_.player, view_.player_radius);
  }
}

void LibraryMedia::PictureChanged(const base::FilePath& path) {
  const auto found = rows_.find(path);
  if (found == rows_.end()) {
    return;
  }
  auto& row = found->second;
  const auto picture = pictures_.Find(row.file);
  if (picture.image != row.picture.image) {
    row.picture = picture;
    resend_ |= !Send(row);
  }
}

void LibraryMedia::PreviewReady(const base::FilePath& path, KrImageId image) {
  const auto* api = Api();
  const auto row = rows_.find(path);
  if (row != rows_.end() && AsksForPictures()) {
    std::ignore =
        api->set_library_media_preview(api->self, row->second.id, image);
  }
}

bool LibraryMedia::Send(const Row& row) const {
  const auto* api = Api();
  if (!api) {
    return false;
  }
  const auto& file = row.file;
  const std::string title = file.path.BaseName().AsUTF8Unsafe();
  const std::string folder = file.root.AsUTF8Unsafe();
  const std::string folder_name = file.root.BaseName().AsUTF8Unsafe();
  const std::string path = file.path.AsUTF8Unsafe();
  const KrLibraryItem item{
      .struct_size = sizeof(item),
      .id = row.id,
      .section = KR_LIBRARY_MEDIA,
      .flags = (file.video ? KR_LIBRARY_ITEM_VIDEO : 0u) |
               (file.plays ? KR_LIBRARY_ITEM_PLAYS : 0u) |
               (row.picture.icon ? KR_LIBRARY_ITEM_FILE : 0u),
      .title = Borrow(title),
      .image = row.picture.image,
      .time_ms = file.modified.InMillisecondsSinceUnixEpoch(),
      .folder_key = Borrow(folder),
      .folder_name = Borrow(folder_name),
      .file_path = Borrow(path),
      .opener = Borrow(file.opener)};
  return api->upsert_library_item(api->self, &item, row.before) == KR_OK;
}

const LibraryMedia::Row* LibraryMedia::Find(KrLibraryItemId item) const {
  if (!item) {
    return nullptr;
  }
  const auto row = std::ranges::find(
      rows_, item, [](const auto& entry) { return entry.second.id; });
  return row != rows_.end() ? &row->second : nullptr;
}

}  // namespace krypton_ui
