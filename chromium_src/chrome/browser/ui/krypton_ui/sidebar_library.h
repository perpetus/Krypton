#ifndef CHROME_BROWSER_UI_KRYPTON_UI_SIDEBAR_LIBRARY_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_SIDEBAR_LIBRARY_H_

#include <cstdint>
#include <memory>

#include "chrome/browser/ui/krypton_ui/include/krypton_ui/abi/core/types.h"

struct KrLibraryHistoryQuery;
struct KrLibraryMediaView;

class BrowserWindowInterface;
namespace ui {
class MenuModel;
}
namespace krypton_ui {
class WindowSession;
class NativeImages;
class SidebarDownloads;
class LibraryFavicons;
class SidebarLibrary {
 public:
  SidebarLibrary(BrowserWindowInterface& browser,
                 WindowSession& session,
                 SidebarDownloads& downloads,
                 LibraryFavicons& favicons,
                 NativeImages& images);
  ~SidebarLibrary();
  SidebarLibrary(const SidebarLibrary&) = delete;
  SidebarLibrary& operator=(const SidebarLibrary&) = delete;
  void Initialize();
  void Visibility(uint32_t section, bool visible);
  void Command(uint32_t section, uint64_t item, uint32_t command);
  KrResult SetHistoryQuery(const KrLibraryHistoryQuery* query);
  KrResult LoadMoreHistory(uint64_t generation);
  KrResult SetMediaView(const KrLibraryMediaView* view);
  void UpdateImageScale(float scale);
  std::unique_ptr<ui::MenuModel> CreateMenu(uint64_t item);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace krypton_ui
#endif
