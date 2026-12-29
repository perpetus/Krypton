// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#ifndef BASE_I18N_REGEX_SEARCHER_H_
#define BASE_I18N_REGEX_SEARCHER_H_

#include <stddef.h>

#include <atomic>
#include <memory>
#include <optional>
#include <string_view>

#include "base/i18n/base_i18n_export.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"

struct URegularExpression;

namespace base::i18n {

struct BASE_I18N_EXPORT RegexDeleter {
  void operator()(URegularExpression* regex) const;
};

// A regular expression that a person typed, for searching text with. ^ and $
// match at each line.
class BASE_I18N_EXPORT RegexPattern
    : public base::RefCountedThreadSafe<RegexPattern> {
 public:
  // Returns null if `pattern` isn't a regular expression.
  static scoped_refptr<RegexPattern> Create(std::u16string_view pattern,
                                            bool case_sensitive);

  RegexPattern(const RegexPattern&) = delete;
  RegexPattern& operator=(const RegexPattern&) = delete;

 private:
  friend class base::RefCountedThreadSafe<RegexPattern>;
  friend class RegexSearcher;

  explicit RegexPattern(std::unique_ptr<URegularExpression, RegexDeleter>);
  ~RegexPattern();

  const std::unique_ptr<URegularExpression, RegexDeleter> regex_;
  // Searches that took too long. After a few of them the pattern finds nothing
  // more, so that it can't hang a page with many texts.
  std::atomic<int> timeouts_ = 0;
};

// Finds the matches in one text after another.
class BASE_I18N_EXPORT RegexSearcher {
 public:
  struct Match {
    size_t start;
    size_t length;
  };

  explicit RegexSearcher(scoped_refptr<RegexPattern> pattern);
  RegexSearcher(const RegexSearcher&) = delete;
  RegexSearcher& operator=(const RegexSearcher&) = delete;
  ~RegexSearcher();

  // `text` has to outlive the search.
  void SetText(std::u16string_view text);
  // Makes Next() start here.
  void SetOffset(size_t offset);
  // Matches don't overlap, and none is empty. The characters that searchable
  // text has in place of images and other objects don't start or end one.
  [[nodiscard]] std::optional<Match> Next();

 private:
  const scoped_refptr<RegexPattern> pattern_;
  const std::unique_ptr<URegularExpression, RegexDeleter> regex_;
  std::u16string_view text_;
  bool done_ = true;
};

}  // namespace base::i18n

#endif  // BASE_I18N_REGEX_SEARCHER_H_
