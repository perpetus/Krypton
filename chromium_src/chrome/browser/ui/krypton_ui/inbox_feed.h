// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.
#ifndef CHROME_BROWSER_UI_KRYPTON_UI_INBOX_FEED_H_
#define CHROME_BROWSER_UI_KRYPTON_UI_INBOX_FEED_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "url/gurl.h"

namespace base {
class Value;
}

namespace krypton_ui {

// A mailbox signs in at most this many accounts that previews look for.
inline constexpr int kMaxInboxSlots = 5;
inline constexpr size_t kMaxInboxResponseBytes = 2 * 1024 * 1024;

struct InboxMessage {
  std::string id;  // Empty when the feed gave none that is safe to open.
  std::string sender;
  std::string subject;
  std::string snippet;
  int64_t time_ms = 0;  // Unix time; zero when unknown.
};

struct InboxFeed {
  std::string email;  // Empty when the feed does not name its account.
  uint32_t unread_count = 0;
  std::vector<InboxMessage> messages;  // Newest first.
};

// Whether `url` is a page of the supported mail site.
[[nodiscard]] bool IsInboxUrl(const GURL& url);

// The account an inbox address names: a position such as "1", or an email
// address, always lowercase. "0" when it names none.
[[nodiscard]] std::string InboxScope(const GURL& url);
// The position in a scope, unless it is an email address.
[[nodiscard]] std::optional<int> InboxScopeSlot(std::string_view scope);

[[nodiscard]] GURL InboxFeedUrl(int slot);
[[nodiscard]] GURL InboxPageUrl(int slot);
[[nodiscard]] GURL InboxComposeUrl(int slot);
// `id` must pass IsInboxMessageId().
[[nodiscard]] GURL InboxMessageUrl(int slot, std::string_view id);
// Whether `id` holds only characters that are safe in an address fragment.
[[nodiscard]] bool IsInboxMessageId(std::string_view id);

// Reads an unread feed that data_decoder has already parsed in its sandbox.
// Pure and bounded. Nullopt when `tree` is not a feed.
[[nodiscard]] std::optional<InboxFeed> ParseInboxFeed(const base::Value& tree);

}  // namespace krypton_ui

#endif  // CHROME_BROWSER_UI_KRYPTON_UI_INBOX_FEED_H_
