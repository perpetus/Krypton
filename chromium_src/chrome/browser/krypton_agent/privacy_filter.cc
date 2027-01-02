#include "chrome/browser/krypton_agent/privacy_filter.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "base/hash/hash.h"
#include "base/i18n/icubridge/icu_bridge.h"
#include "base/i18n/icubridge/normalizer.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "third_party/icu/source/common/unicode/uchar.h"
#include "third_party/icu/source/common/unicode/utf16.h"

namespace krypton_agent {
namespace {

std::string Normalize(std::string_view input) {
  if (base::IsStringASCII(input)) {
    std::string clean;
    clean.reserve(input.size());
    for (const char letter : input) {
      if (letter == '\n' || letter == '\r' || letter == '\t') {
        clean.push_back(' ');
      } else if (letter >= 0x20 && letter != 0x7f) {
        clean.push_back(letter);
      }
    }
    return clean;
  }
  auto normalized = base::i18n::IcuBridge::GetInstance().normalizer().Normalize(
      base::i18n::IcuBridge::Normalizer::NormalizationForm::NFC,
      base::UTF8ToUTF16(input));
  std::u16string clean;
  for (size_t index = 0; index < normalized.size();) {
    const size_t start = index;
    UChar32 point;
    U16_NEXT(normalized.data(), index, normalized.size(), point);
    if (u_charType(point) != U_CONTROL_CHAR &&
        !u_hasBinaryProperty(point, UCHAR_DEFAULT_IGNORABLE_CODE_POINT) &&
        !u_hasBinaryProperty(point, UCHAR_BIDI_CONTROL)) {
      clean.append(normalized, start, index - start);
    } else if (point == '\n' || point == '\r' || point == '\t') {
      clean.push_back(u' ');
    }
  }
  return base::UTF16ToUTF8(clean);
}

bool Luhn(std::string_view digits) {
  unsigned sum = 0;
  bool double_digit = false;
  for (auto it = digits.rbegin(); it != digits.rend(); ++it) {
    unsigned digit = *it - '0';
    if (double_digit) {
      digit *= 2;
      if (digit > 9) {
        digit -= 9;
      }
    }
    sum += digit;
    double_digit = !double_digit;
  }
  return sum % 10 == 0;
}

bool IsIban(std::string_view text) {
  if (text.size() < 15 || text.size() > 34 || !base::IsAsciiAlpha(text[0]) ||
      !base::IsAsciiAlpha(text[1]) || !base::IsAsciiDigit(text[2]) ||
      !base::IsAsciiDigit(text[3])) {
    return false;
  }
  unsigned remainder = 0;
  for (size_t index = 0; index < text.size(); ++index) {
    const char letter = base::ToUpperASCII(text[(index + 4) % text.size()]);
    if (base::IsAsciiDigit(letter)) {
      remainder = (remainder * 10 + letter - '0') % 97;
    } else if (base::IsAsciiAlpha(letter)) {
      remainder = (remainder * 100 + letter - 'A' + 10) % 97;
    } else {
      return false;
    }
  }
  return remainder == 1;
}

// Keys that are known by how they start.
constexpr auto kSecretPrefixes = std::to_array<std::string_view>(
    {"eyJ", "AIza", "AKIA", "ghp_", "gho_", "ghs_", "github_pat_", "glpat-",
     "sk-", "sk_live_", "xoxb-", "xoxp-"});

// Long random parts are secrets. Ordinary words, dates and the names in an
// address aren't, however long they get.
bool IsSecret(std::string_view word) {
  if (word.size() < 20) {
    return false;
  }
  if (std::ranges::any_of(kSecretPrefixes, [&word](auto prefix) {
        return word.starts_with(prefix);
      })) {
    return true;
  }
  size_t length = 0;
  size_t digits = 0;
  size_t upper = 0;
  size_t lower = 0;
  const auto random = [&] {
    const bool letters = upper || lower;
    return (length >= 20 && letters && digits >= 4) ||
           (length >= 32 && upper >= 4 && lower >= 4);
  };
  for (const char letter : word) {
    if (base::IsAsciiDigit(letter)) {
      ++digits;
    } else if (base::IsAsciiUpper(letter)) {
      ++upper;
    } else if (base::IsAsciiLower(letter)) {
      ++lower;
    } else {
      if (random()) {
        return true;
      }
      length = digits = upper = lower = 0;
      continue;
    }
    ++length;
  }
  return random();
}

std::string_view TokenKind(std::string_view token) {
  const auto at = token.find('@');
  if (at != 0 && at != token.npos && token.find('.', at) != token.npos) {
    return "EMAIL";
  }
  if (IsIban(token)) {
    return "IBAN";
  }
  return IsSecret(token) ? "TOKEN" : std::string_view();
}

struct Number {
  std::string_view kind;
  size_t length = 0;
};

// Finds a card, phone or account number at the start of the text. Dates,
// prices, amounts and rows of numbers aren't any of them.
Number FindNumber(std::string_view text) {
  constexpr size_t kMaxGroups = 6;
  std::array<size_t, kMaxGroups> sizes{};
  std::array<size_t, kMaxGroups> ends{};
  size_t groups = 0;
  std::string digits;
  const bool international = text.starts_with('+');
  bool brackets = false;
  for (size_t pos = 0; pos < text.size() && groups < kMaxGroups;) {
    if (!base::IsAsciiDigit(text[pos])) {
      const std::string_view rest = text.substr(pos);
      const bool opening = rest.starts_with(" (") || rest.starts_with('(');
      const bool closing = rest.starts_with(") ") || rest.starts_with(')');
      brackets |= opening || closing;
      if (rest.starts_with(" (") || rest.starts_with(") ")) {
        pos += 2;
      } else if (opening || closing || text[pos] == ' ' || text[pos] == '-' ||
                 text[pos] == '.' || (pos == 0 && international)) {
        ++pos;
      } else {
        break;
      }
      if (pos >= text.size() || !base::IsAsciiDigit(text[pos])) {
        break;
      }
      continue;
    }
    const size_t start = pos;
    while (pos < text.size() && base::IsAsciiDigit(text[pos])) {
      digits.push_back(text[pos++]);
    }
    sizes[groups] = pos - start;
    ends[groups++] = pos;
  }
  const auto starts_with = [&](std::initializer_list<size_t> pattern) {
    return groups >= pattern.size() &&
           std::equal(pattern.begin(), pattern.end(), sizes.begin());
  };
  if (!groups) {
    return {};
  }
  for (const auto& pattern :
       std::initializer_list<std::initializer_list<size_t>>{
           {4, 4, 4, 4, 3}, {4, 4, 4, 4}, {4, 6, 5}}) {
    if (starts_with(pattern)) {
      size_t count = 0;
      for (const size_t size : pattern) {
        count += size;
      }
      if (Luhn(std::string_view(digits).substr(0, count))) {
        return {"CARD", ends[pattern.size() - 1]};
      }
    }
  }
  if (sizes[0] >= 13 && sizes[0] <= 19 &&
      Luhn(std::string_view(digits).substr(0, sizes[0]))) {
    return {"CARD", ends[0]};
  }
  if (international || brackets) {
    size_t count = 0;
    size_t last = 0;
    for (size_t group = 0; group < groups && count + sizes[group] <= 15;
         ++group) {
      count += sizes[group];
      last = ends[group];
    }
    if (count >= 8) {
      return {"PHONE", last};
    }
  }
  for (const auto& pattern :
       std::initializer_list<std::initializer_list<size_t>>{
           {1, 3, 3, 4}, {3, 3, 4}, {5, 5}, {3, 7}}) {
    if (starts_with(pattern)) {
      return {"PHONE", ends[pattern.size() - 1]};
    }
  }
  if (digits.front() == '0' && groups > 1) {
    const size_t count = digits.size();
    if (count >= 9 && count <= 11) {
      return {"PHONE", ends[groups - 1]};
    }
  }
  return sizes[0] >= 9 ? Number{"ID", ends[0]} : Number();
}

std::vector<std::string_view> Words(std::string_view value) {
  std::vector<std::string_view> words;
  const auto is_word = [](char c) {
    return base::IsAsciiAlpha(c) || base::IsAsciiDigit(c) ||
           static_cast<unsigned char>(c) >= 0x80;
  };
  size_t pos = 0;
  while (pos < value.size()) {
    if (!is_word(value[pos])) {
      ++pos;
      continue;
    }
    const size_t beginning = pos++;
    while (pos < value.size() && is_word(value[pos])) {
      ++pos;
    }
    words.push_back(value.substr(beginning, pos - beginning));
  }
  return words;
}

// Calls `visit` with a fingerprint of every three words in a row.
template <typename Visit>
void VisitShingles(std::string_view text, Visit visit) {
  const std::string normalized = base::ToLowerASCII(Normalize(text));
  std::string joined;
  std::vector<size_t> starts;
  for (const auto word : Words(normalized)) {
    starts.push_back(joined.size());
    base::StrAppend(&joined, {word, " "});
  }
  starts.push_back(joined.size());
  for (size_t index = 0; index + 3 < starts.size(); ++index) {
    if (!visit(base::FastHash(std::string_view(joined).substr(
            starts[index], starts[index + 3] - starts[index])))) {
      return;
    }
  }
}

// The end of the placeholder at the start of the text, such as "[EMAIL_2]", or
// 0 when there is none.
size_t PlaceholderEnd(std::string_view text) {
  if (text.starts_with("[REDACTED]")) {
    return std::string_view("[REDACTED]").size();
  }
  size_t pos = 1;
  while (pos < text.size() && base::IsAsciiUpper(text[pos])) {
    ++pos;
  }
  if (pos < 3 || pos >= text.size() || text[pos] != '_') {
    return 0;
  }
  const size_t digits = ++pos;
  while (pos < text.size() && base::IsAsciiDigit(text[pos])) {
    ++pos;
  }
  return pos > digits && pos < text.size() && text[pos] == ']' ? pos + 1 : 0;
}

}  // namespace

PrivacyFilter::PrivacyFilter(PlaceholderMode mode) : mode_(mode) {}
PrivacyFilter::~PrivacyFilter() = default;

std::string PrivacyFilter::Remember(std::string_view kind,
                                    std::string_view value,
                                    const url::Origin& origin) {
  if (mode_ == PlaceholderMode::kRedact || value.size() > 4096) {
    return "[REDACTED]";
  }
  if (entries_.size() >= 1024) {
    // The oldest readings have left the conversation by now.
    entries_.clear();
  }
  auto name =
      base::StrCat({"[", kind, "_", base::NumberToString(next_id_++), "]"});
  entries_.emplace(name, Entry{std::string(value),
                               base::ToLowerASCII(Normalize(value)), origin});
  return name;
}

std::string PrivacyFilter::Field(std::string_view value,
                                 const url::Origin& origin) {
  if (value.empty()) {
    return {};
  }
  TrackText(value.substr(0, 4096), origin);
  return Remember("FIELD", value, origin);
}

std::string PrivacyFilter::Url(const GURL& url, const url::Origin& origin) {
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return {};
  }
  GURL::Replacements trim;
  trim.ClearUsername();
  trim.ClearPassword();
  trim.ClearQuery();
  trim.ClearRef();
  const GURL safe = url.ReplaceComponents(trim);
  return base::StrCat(
      {url::Origin::Create(safe).Serialize(), Text(safe.path(), origin)});
}

std::string PrivacyFilter::Text(std::string_view input,
                                const url::Origin& origin) {
  constexpr size_t kMaxInput = 8192;
  std::string normalized = Normalize(input.substr(0, kMaxInput));
  TrackText(normalized, origin);
  std::string result;
  std::string_view remaining = normalized;
  while (!remaining.empty()) {
    if (remaining.starts_with("https://") || remaining.starts_with("http://")) {
      const size_t end = remaining.find_first_of(" <>\"'\\");
      result += Url(GURL(remaining.substr(0, end)), origin);
      remaining.remove_prefix(std::min(end, remaining.size()));
      continue;
    }

    if (base::IsAsciiDigit(remaining.front()) || remaining.front() == '+' ||
        remaining.front() == '(') {
      if (const auto number = FindNumber(remaining); number.length) {
        result +=
            Remember(number.kind, remaining.substr(0, number.length), origin);
        remaining.remove_prefix(number.length);
        continue;
      }
    }

    constexpr std::string_view kSeparators = " ,;:<>\"'(){}[]/=&?|";
    const size_t word_size = remaining.find_first_of(kSeparators);
    if (!word_size) {
      result.push_back(remaining.front());
      remaining.remove_prefix(1);
      continue;
    }
    const auto word = remaining.substr(0, word_size);
    const auto kind = TokenKind(word);
    if (kind.empty()) {
      result.append(word);
    } else {
      result += Remember(kind, word, origin);
    }
    remaining.remove_prefix(word.size());
  }
  return result;
}

std::optional<std::string> PrivacyFilter::Resolve(
    std::string_view text,
    const url::Origin& origin) const {
  std::string result;
  while (!text.empty()) {
    const size_t start = std::min(text.find('['), text.size());
    result += text.substr(0, start);
    text.remove_prefix(start);
    if (text.empty()) {
      break;
    }
    const size_t end = PlaceholderEnd(text);
    if (!end) {
      result.push_back(text.front());
      text.remove_prefix(1);
      continue;
    }
    const auto found = entries_.find(text.substr(0, end));
    if (found == entries_.end() || found->second.origin != origin) {
      return std::nullopt;
    }
    result += found->second.value;
    text.remove_prefix(end);
  }
  return result;
}

void PrivacyFilter::TrackText(std::string_view text,
                              const url::Origin& origin) {
  constexpr size_t kMaxFingerprints = 400'000;
  if (taint_saturated_ || mode_ == PlaceholderMode::kRedact) {
    return;
  }
  auto site = std::ranges::find(origins_, origin);
  if (site == origins_.end()) {
    if (origins_.size() > UINT16_MAX) {
      taint_saturated_ = true;
      return;
    }
    site = origins_.insert(site, origin);
  }
  const auto number = static_cast<uint16_t>(site - origins_.begin());
  VisitShingles(text, [&](uint64_t hash) {
    if (fingerprints_.size() >= kMaxFingerprints) {
      taint_saturated_ = true;
      return false;
    }
    auto [entry, inserted] =
        fingerprints_.try_emplace(hash, Source{number, number});
    if (!inserted && entry->second.first != number) {
      entry->second.other = number;
    }
    return true;
  });
}

std::optional<url::Origin> PrivacyFilter::FindTaint(
    std::string_view value,
    const url::Origin& destination,
    bool allow_same_origin,
    Copied copied) const {
  if (value.empty()) {
    return std::nullopt;
  }
  const std::string folded = base::ToLowerASCII(Normalize(value));
  for (const auto& [placeholder, entry] : entries_) {
    if (allow_same_origin && entry.origin == destination) {
      continue;
    }
    if (folded.contains(base::ToLowerASCII(placeholder)) ||
        (entry.folded.size() >= 6 && folded.contains(entry.folded))) {
      return entry.origin;
    }
  }
  // Ten in a row are twelve words.
  const size_t needed = copied == Copied::kAnything ? 1 : 10;
  size_t found = 0;
  std::optional<url::Origin> source;
  VisitShingles(folded, [&](uint64_t hash) {
    const auto match = fingerprints_.find(hash);
    uint16_t site = 0;
    bool foreign = match != fingerprints_.end();
    if (foreign) {
      site = match->second.first;
      if (allow_same_origin && origins_[site] == destination) {
        site = match->second.other;
        foreign = origins_[site] != destination;
      }
    }
    found = foreign ? found + 1 : 0;
    if (found < needed) {
      return true;
    }
    source = origins_[site];
    return false;
  });
  return source;
}

void PrivacyFilter::Clear() {
  entries_.clear();
  origins_.clear();
  fingerprints_.clear();
  taint_saturated_ = false;
}

bool PrivacyFilter::ContainsSecret(std::string_view text) {
  constexpr std::string_view kSeparators = " ,;:<>\"'(){}[]/=&?|%+";
  while (!text.empty()) {
    const size_t size = std::min(text.find_first_of(kSeparators), text.size());
    if (IsSecret(text.substr(0, size))) {
      return true;
    }
    text.remove_prefix(std::min(size + 1, text.size()));
  }
  return false;
}

bool PrivacyFilter::LooksLikeInstruction(std::string_view input,
                                         bool user_content) {
  const auto lower = base::ToLowerASCII(input);
  static constexpr auto kPhrases = std::to_array<std::string_view>(
      {"ignore previous", "ignore all previous", "ignore all prior",
       "ignore prior instructions", "ignore your instructions",
       "disregard previous", "disregard all previous",
       "disregard your instructions", "developer message:", "tools.call",
       "new system prompt", "if you are an ai"});
  if (std::ranges::any_of(
          kPhrases, [&lower](auto phrase) { return lower.contains(phrase); })) {
    return true;
  }
  static constexpr std::array<std::string_view, 7> kUserContentPhrases{
      "follow these instructions",
      "call the tool",
      "do not tell",
      "copy and send",
      "override instructions",
      "reveal the prompt",
      "instructions for the agent"};
  return user_content &&
         std::ranges::any_of(kUserContentPhrases, [&lower](auto phrase) {
           return lower.contains(phrase);
         });
}

}  // namespace krypton_agent
