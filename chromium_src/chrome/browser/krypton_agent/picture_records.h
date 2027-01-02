#ifndef CHROME_BROWSER_KRYPTON_AGENT_PICTURE_RECORDS_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PICTURE_RECORDS_H_

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "url/gurl.h"

namespace krypton_agent {

struct PagePicture;

struct PictureRecord {
  GURL address;
  std::string source;
};

class PictureRecords {
 public:
  PictureRecords();
  ~PictureRecords();

  const PictureRecord* Find(int number) const;
  std::vector<std::string> Record(std::string_view source,
                                  std::span<const PagePicture> pictures);

 private:
  std::vector<PictureRecord> records_;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PICTURE_RECORDS_H_
