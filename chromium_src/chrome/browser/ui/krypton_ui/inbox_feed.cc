// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#include "chrome/browser/ui/krypton_ui/inbox_feed.h"

#include <algorithm>

#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "base/values.h"
#include "net/base/url_util.h"
#include "services/data_decoder/public/cpp/safe_xml_parser.h"

namespace krypton_ui {
namespace {

constexpr char kInboxHost[] = "mail.google.com";
constexpr char kAccountPath[] = "/mail/u/";
constexpr size_t kMaxMessages = 100;
constexpr size_t kMaxIdBytes = 128;
constexpr size_t kMaxEmailBytes = 320;
constexpr size_t kMaxTitleBytes = 1024;
constexpr size_t kMaxSnippetBytes = 2048;
constexpr unsigned kMaxTextDepth = 8;

std::string LocalName(const base::Value& node) {
  std::string name;
  data_decoder::GetXmlElementTagName(node, &name);
  if (const auto colon = name.rfind(':'); colon != std::string::npos) {
    name.erase(0, colon + 1);
  }
  return name;
}

const base::Value* Child(const base::Value* node, std::string_view name) {
  const auto* children =
      node ? data_decoder::GetXmlElementChildren(*node) : nullptr;
  if (children) {
    for (const auto& child : *children) {
      if (LocalName(child) == name) {
        return &child;
      }
    }
  }
  return nullptr;
}

void AppendText(const base::Value& node,
                size_t max_bytes,
                unsigned depth,
                std::string& result) {
  if (std::string text; data_decoder::GetXmlElementText(node, &text)) {
    result += text;
    return;
  }
  const auto* children = data_decoder::GetXmlElementChildren(node);
  if (!children || depth == kMaxTextDepth) {
    return;
  }
  for (const auto& child : *children) {
    if (result.size() >= max_bytes) {
      return;
    }
    AppendText(child, max_bytes, depth + 1, result);
  }
}

// One line of plain text, cut at a character boundary.
std::string Text(const base::Value* node, size_t max_bytes) {
  std::string text;
  if (node) {
    AppendText(*node, max_bytes, 0, text);
  }
  if (!base::IsStringUTF8(text)) {
    return {};
  }
  text = base::UTF16ToUTF8(
      base::CollapseWhitespace(base::UTF8ToUTF16(text), true));
  return std::string(base::TruncateUTF8ToByteSize(text, max_bytes));
}

std::string FirstText(const base::Value* node,
                      std::string_view name,
                      std::string_view fallback,
                      size_t max_bytes) {
  auto text = Text(Child(node, name), max_bytes);
  return text.empty() ? Text(Child(node, fallback), max_bytes) : text;
}

std::string MessageId(const base::Value& entry) {
  const auto* link = Child(&entry, "link");
  if (!link) {
    return {};
  }
  const GURL url(data_decoder::GetXmlElementAttribute(*link, "href"));
  std::string id;
  return url.is_valid() &&
                 net::GetValueForKeyInQuery(url, "message_id", &id) &&
                 IsInboxMessageId(id)
             ? id
             : std::string();
}

int64_t MessageTime(const base::Value& entry) {
  const auto text = FirstText(&entry, "modified", "issued", kMaxIdBytes);
  base::Time time;
  return !text.empty() && base::Time::FromUTCString(text.c_str(), &time) &&
                 time > base::Time::UnixEpoch()
             ? time.InMillisecondsSinceUnixEpoch()
             : 0;
}

// The feed's title ends "... for name@host".
std::string AccountEmail(const base::Value& feed) {
  const auto title = Text(Child(&feed, "title"), kMaxTitleBytes);
  const auto words = base::SplitStringPiece(title, " ", base::KEEP_WHITESPACE,
                                            base::SPLIT_WANT_NONEMPTY);
  for (size_t i = 1; i < words.size(); ++i) {
    const auto at = words[i].find('@');
    if (words[i - 1] == "for" && at != std::string_view::npos && at > 0 &&
        at + 1 < words[i].size() && words[i].size() <= kMaxEmailBytes) {
      return base::ToLowerASCII(words[i]);
    }
  }
  return {};
}

GURL AccountUrl(int slot, std::string_view rest) {
  return GURL(base::StrCat({"https://", kInboxHost, kAccountPath,
                            base::NumberToString(slot), "/", rest}));
}

}  // namespace

bool IsInboxUrl(const GURL& url) {
  return url.SchemeIs("https") && url.host() == kInboxHost &&
         url.EffectiveIntPort() == 443;
}

std::string InboxScope(const GURL& url) {
  std::string scope;
  if (const auto path = std::string(url.path());
      path.starts_with(kAccountPath)) {
    const auto rest =
        std::string_view(path).substr(std::string_view(kAccountPath).size());
    scope = base::UnescapeURLComponent(
        rest.substr(0, rest.find('/')),
        base::UnescapeRule::URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS);
  }
  if (scope.empty()) {
    net::GetValueForKeyInQuery(url, "authuser", &scope);
  }
  if (scope.empty() || scope.size() > kMaxEmailBytes) {
    return "0";
  }
  scope = base::ToLowerASCII(scope);
  // Any other text can't name an account, so it means the first one.
  return InboxScopeSlot(scope) || scope.find('@') != std::string::npos ? scope
                                                                      : "0";
}

std::optional<int> InboxScopeSlot(std::string_view scope) {
  int slot = 0;
  return base::StringToInt(scope, &slot) && slot >= 0 && slot < 100
             ? std::optional(slot)
             : std::nullopt;
}

GURL InboxFeedUrl(int slot) {
  return AccountUrl(slot, "feed/atom");
}

GURL InboxPageUrl(int slot) {
  return AccountUrl(slot, "#inbox");
}

GURL InboxComposeUrl(int slot) {
  return AccountUrl(slot, "#inbox?compose=new");
}

GURL InboxMessageUrl(int slot, std::string_view id) {
  return AccountUrl(slot, base::StrCat({"#inbox/", id}));
}

bool IsInboxMessageId(std::string_view id) {
  return !id.empty() && id.size() <= kMaxIdBytes &&
         std::ranges::all_of(id, [](char c) {
           return base::IsAsciiAlphaNumeric(c) || c == '-' || c == '_';
         });
}

std::optional<InboxFeed> ParseInboxFeed(const base::Value& tree) {
  if (LocalName(tree) != "feed") {
    return std::nullopt;
  }
  InboxFeed feed;
  feed.email = AccountEmail(tree);
  size_t entries = 0;
  if (const auto* children = data_decoder::GetXmlElementChildren(tree)) {
    for (const auto& entry : *children) {
      if (LocalName(entry) != "entry") {
        continue;
      }
      ++entries;
      if (feed.messages.size() == kMaxMessages) {
        continue;
      }
      feed.messages.push_back(
          {MessageId(entry),
           FirstText(Child(&entry, "author"), "name", "email", kMaxTitleBytes),
           Text(Child(&entry, "title"), kMaxTitleBytes),
           Text(Child(&entry, "summary"), kMaxSnippetBytes),
           MessageTime(entry)});
    }
  }
  std::ranges::stable_sort(feed.messages, std::ranges::greater(),
                           &InboxMessage::time_ms);
  // The feed lists only its latest messages, but counts all of them.
  uint32_t total = 0;
  if (!base::StringToUint(Text(Child(&tree, "fullcount"), kMaxIdBytes),
                          &total)) {
    total = 0;
  }
  feed.unread_count = std::max(total, static_cast<uint32_t>(entries));
  return feed;
}

}  // namespace krypton_ui
