#ifndef CHROME_BROWSER_KRYPTON_AGENT_HTML_PICTURE_REFS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_HTML_PICTURE_REFS_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_map.h"

namespace krypton_agent {

std::vector<int> FindHtmlPictureRefs(std::string_view html);
std::string ReplaceHtmlPictureRefs(
    std::string_view html,
    const base::flat_map<int, std::string>& images);

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_HTML_PICTURE_REFS_H_
