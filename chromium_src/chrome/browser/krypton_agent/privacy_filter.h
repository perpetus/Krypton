#ifndef CHROME_BROWSER_KRYPTON_AGENT_PRIVACY_FILTER_H_
#define CHROME_BROWSER_KRYPTON_AGENT_PRIVACY_FILTER_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/flat_map.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_map.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace krypton_agent {

// Keeps personal data and secrets out of what a provider gets, and knows which
// site a text came from.
class PrivacyFilter {
 public:
  enum class PlaceholderMode { kKeep, kRedact };
  // How much copied text counts: a page's own words in a question are normal,
  // whole passages aren't. Any trace counts after a page tried to give orders.
  enum class Copied { kPassage, kAnything };

  explicit PrivacyFilter(PlaceholderMode mode = PlaceholderMode::kKeep);
  ~PrivacyFilter();

  std::string Text(std::string_view input, const url::Origin& origin);
  // The address without its query, which can hold personal data.
  std::string Url(const GURL& url, const url::Origin& origin);
  std::string Field(std::string_view value, const url::Origin& origin);

  // Puts the values back for the placeholders of the same site. Returns
  // nothing for a placeholder of another site or one that is gone.
  std::optional<std::string> Resolve(std::string_view text,
                                     const url::Origin& origin) const;
  // The other site that the value was copied from.
  std::optional<url::Origin> FindTaint(std::string_view value,
                                       const url::Origin& destination,
                                       bool allow_same_origin,
                                       Copied copied) const;
  bool taint_saturated() const { return taint_saturated_; }
  void Clear();

  static bool LooksLikeInstruction(std::string_view input,
                                   bool user_content = false);
  // Whether the text contains a key, a session ID or another long random part.
  static bool ContainsSecret(std::string_view text);

 private:
  struct Entry {
    std::string value;
    std::string folded;
    url::Origin origin;
  };
  // The sites that had the same words, as places in `origins_`.
  struct Source {
    uint16_t first;
    uint16_t other;
  };

  std::string Remember(std::string_view kind,
                       std::string_view value,
                       const url::Origin& origin);
  void TrackText(std::string_view text, const url::Origin& origin);

  const PlaceholderMode mode_;
  base::flat_map<std::string, Entry, std::less<>> entries_;
  std::vector<url::Origin> origins_;
  absl::flat_hash_map<uint64_t, Source> fingerprints_;
  bool taint_saturated_ = false;
  unsigned next_id_ = 1;
};

}  // namespace krypton_agent

#endif  // CHROME_BROWSER_KRYPTON_AGENT_PRIVACY_FILTER_H_
