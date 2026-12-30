// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_head.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "chrome/browser/win/krypton_update_signature.h"

namespace krypton {
namespace {

using std::string_view_literals::operator""sv;

// "KRHD", version 1.0, object kind 1, signature profile 1, JSON body, and
// three bytes that must be zero.
constexpr std::string_view kHeaderStart = "KRHD\1\0\1\1\1\0\0\0"sv;
constexpr size_t kHeaderBytes = 16;
constexpr size_t kSignatureBytes = 64;
constexpr std::string_view kSignedPrefix = "Krypton update channel head v1\0"sv;
constexpr int64_t kLongestValiditySeconds = 7'776'000;
constexpr int64_t kClockToleranceSeconds = 300;

// JSONReader keeps the last of two members with one name, while the signed
// format allows only one. `json` has already been read successfully.
bool HasRepeatedMember(std::string_view json) {
  std::vector<std::set<std::string>> levels;
  for (size_t i = 0; i < json.size(); ++i) {
    switch (json[i]) {
      case '{':
      case '[':
        levels.emplace_back();
        break;
      case '}':
      case ']':
        levels.pop_back();
        break;
      case '"': {
        const size_t begin = i++;
        while (i < json.size() && json[i] != '"') {
          i += json[i] == '\\' ? 2 : 1;
        }
        // Only a member's name is a text with a colon after it.
        const size_t next = json.find_first_not_of(" \t\r\n", i + 1);
        if (next == std::string_view::npos || json[next] != ':') {
          break;
        }
        auto name = base::JSONReader::Read(json.substr(begin, i + 1 - begin),
                                           base::JSON_PARSE_RFC);
        if (!name || !name->is_string() || levels.empty() ||
            !levels.back().insert(std::move(*name).TakeString()).second) {
          return true;
        }
        break;
      }
      default:
        break;
    }
  }
  return false;
}

// A positive number written in digits, without a sign or leading zeroes.
std::optional<int64_t> ReadDecimal(const base::DictValue& body,
                                   std::string_view name) {
  const std::string* text = body.FindString(name);
  int64_t value = 0;
  if (!text || text->empty() || text->front() == '0' ||
      !std::ranges::all_of(*text, base::IsAsciiDigit<char>) ||
      !base::StringToInt64(*text, &value)) {
    return std::nullopt;
  }
  return value;
}

std::optional<base::Version> ReadVersion(const base::DictValue& body) {
  const std::string* text = body.FindString("version");
  if (!text) {
    return std::nullopt;
  }
  base::Version version(*text);
  if (!version.IsValid() || version.components().size() != 4 ||
      version.GetString() != *text ||
      std::ranges::any_of(version.components(),
                          [](uint32_t part) { return part > 65'535; })) {
    return std::nullopt;
  }
  return version;
}

bool IsReleaseDigest(const std::string* text) {
  return text && text->size() == 64 &&
         text->find_first_not_of("0123456789abcdef") == std::string::npos;
}

}  // namespace

std::optional<UpdateHead> ParseUpdateHead(std::string_view envelope) {
  if (envelope.size() <= kHeaderBytes + kSignatureBytes ||
      envelope.size() > kUpdateHeadMaxBytes ||
      !envelope.starts_with(kHeaderStart)) {
    return std::nullopt;
  }
  size_t length = 0;
  for (const char byte : envelope.substr(kHeaderStart.size(),
                                         kHeaderBytes - kHeaderStart.size())) {
    length = length * 256 + static_cast<unsigned char>(byte);
  }
  if (length != envelope.size() - kHeaderBytes - kSignatureBytes) {
    return std::nullopt;
  }
  if (!VerifyReleaseSignature(
          {kSignedPrefix, envelope.substr(0, kHeaderBytes + length)},
          envelope.substr(kHeaderBytes + length))) {
    return std::nullopt;
  }

  const std::string_view text = envelope.substr(kHeaderBytes, length);
  if (text.starts_with("\xEF\xBB\xBF")) {
    return std::nullopt;
  }
  const auto body = base::JSONReader::ReadDict(text, base::JSON_PARSE_RFC);
  if (!body || HasRepeatedMember(text)) {
    return std::nullopt;
  }
  const std::string* channel = body->FindString("channel");
  if (!channel || *channel != base::StrCat({"stable/win-", kUpdateProcessor})) {
    return std::nullopt;
  }
  const auto sequence = ReadDecimal(*body, "sequence");
  const auto issued = ReadDecimal(*body, "issued");
  const auto expires = ReadDecimal(*body, "expires");
  auto version = ReadVersion(*body);
  const base::Value* urgency = body->Find("urgency");
  if (!sequence || !issued || !expires || !version || *issued >= *expires ||
      *expires - *issued > kLongestValiditySeconds ||
      !IsReleaseDigest(body->FindString("release_sha256")) ||
      (urgency && !urgency->is_string())) {
    return std::nullopt;
  }
  return UpdateHead{.sequence = *sequence,
                    .issued_seconds = *issued,
                    .expires_seconds = *expires,
                    .version = std::move(*version)};
}

bool IsFresh(const UpdateHead& head, base::Time now) {
  const int64_t seconds = (now - base::Time::UnixEpoch()).InSeconds();
  return head.issued_seconds <= seconds + kClockToleranceSeconds &&
         seconds < head.expires_seconds;
}

bool SameSignedContent(std::string_view envelope, std::string_view other) {
  return envelope.size() == other.size() && envelope.size() > kSignatureBytes &&
         envelope.substr(0, envelope.size() - kSignatureBytes) ==
             other.substr(0, other.size() - kSignatureBytes);
}

}  // namespace krypton
