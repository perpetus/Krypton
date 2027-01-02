#ifndef CHROME_BROWSER_KRYPTON_AGENT_PAGE_PICTURE_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PAGE_PICTURE_H_

#include "components/page_content_annotations/content/page_content_screenshot_service.h"

namespace content {
class RenderWidgetHostView;
}

namespace gfx {
class Rect;
}

namespace krypton_agent {

// Asks for a picture of `area`, which counts in the units of the view. The
// picture has one pixel for each of them on every screen: the service itself
// counts in the screen's pixels, and would cut the area off on a scaled one.
// `whole_page` starts at the top of the page, otherwise where it's scrolled to.
page_content_annotations::PageContentScreenshotService::RequestParams
PictureOf(const gfx::Rect& area,
          const content::RenderWidgetHostView& view,
          bool whole_page);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PAGE_PICTURE_H_
