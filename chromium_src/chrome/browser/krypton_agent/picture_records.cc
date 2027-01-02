#include "chrome/browser/krypton_agent/picture_records.h"

#include <algorithm>

#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/browser/krypton_agent/page_reader.h"
#include "net/base/url_util.h"

namespace krypton_agent {
namespace {

constexpr size_t kPictureLimit = 128;
constexpr size_t kLinesPerReading = 12;

}  // namespace

PictureRecords::PictureRecords() = default;
PictureRecords::~PictureRecords() = default;

const PictureRecord* PictureRecords::Find(int number) const {
  return number > 0 && static_cast<size_t>(number) <= records_.size()
             ? &records_[number - 1]
             : nullptr;
}

std::vector<std::string> PictureRecords::Record(
    std::string_view source,
    std::span<const PagePicture> pictures) {
  if (source.empty()) {
    return {};
  }
  std::vector<std::string> rows;
  for (const auto& image : pictures) {
    const auto caption = base::CollapseWhitespaceASCII(image.caption, false);
    if (rows.size() == kLinesPerReading) {
      break;
    }
    if (caption.empty()) {
      continue;  // The agent couldn't tell what it shows.
    }
    GURL::Replacements modifications;
    modifications.ClearRef();
    auto address = image.address.ReplaceComponents(modifications);
    if (address.HostIsIPAddress() || net::IsLocalhost(address) ||
        address.host().find('.') == std::string::npos ||
        address.DomainIs("local") || address.DomainIs("internal")) {
      continue;
    }
    auto seen =
        std::ranges::find_if(records_, [&](const PictureRecord& record) {
          return record.source == source && record.address == address;
        });
    if (seen == records_.end()) {
      if (records_.size() == kPictureLimit) {
        continue;
      }
      records_.push_back({std::move(address), std::string(source)});
      seen = std::prev(records_.end());
    }
    auto line = base::StrCat({"picture [",
                              base::NumberToString(seen - records_.begin() + 1),
                              "] ", caption});
    if (!std::ranges::contains(rows, line)) {
      rows.push_back(std::move(line));
    }
  }
  return rows;
}

}  // namespace krypton_agent
