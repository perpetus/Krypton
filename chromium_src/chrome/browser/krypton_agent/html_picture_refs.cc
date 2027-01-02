#include "chrome/browser/krypton_agent/html_picture_refs.h"

#include <algorithm>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"

namespace krypton_agent {
namespace {

constexpr std::string_view kPrefix = "krypton-picture:";

struct Reference {
  size_t begin;
  size_t end;
  int number;
};

std::vector<Reference> References(std::string_view html) {
  std::vector<Reference> refs;
  size_t at = 0;
  while ((at = html.find(kPrefix, at)) != std::string_view::npos) {
    const size_t begin = at;
    at += kPrefix.size();
    const size_t digits = at;
    while (at < html.size() && base::IsAsciiDigit(html[at])) {
      ++at;
    }
    int number = 0;
    if (at != digits) {
      base::StringToInt(html.substr(digits, at - digits), &number);
      refs.push_back({begin, at, number});
      if (refs.size() > 16) {
        break;
      }
    }
  }
  return refs;
}

}  // namespace

std::vector<int> FindHtmlPictureRefs(std::string_view html) {
  std::vector<int> numbers;
  const auto refs = References(html);
  if (refs.size() > 16) {
    return {0};
  }
  for (const auto& ref : refs) {
    if (!std::ranges::contains(numbers, ref.number)) {
      numbers.push_back(ref.number);
    }
  }
  return numbers;
}

std::string ReplaceHtmlPictureRefs(
    std::string_view html,
    const base::flat_map<int, std::string>& images) {
  std::string output;
  size_t previous = 0;
  for (const auto& ref : References(html)) {
    output += html.substr(previous, ref.begin - previous);
    if (const auto picture = images.find(ref.number); picture != images.end()) {
      output += picture->second;
    } else {
      output += "data:,";
    }
    previous = ref.end;
  }
  output += html.substr(previous);
  return output;
}

}  // namespace krypton_agent
