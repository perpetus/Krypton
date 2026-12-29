// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "base/i18n/regex_searcher.h"

#include <stdint.h>

#include <algorithm>
#include <utility>

#include "base/check.h"
#include "base/numerics/safe_conversions.h"
#include "third_party/icu/source/i18n/unicode/uregex.h"

namespace base::i18n {
namespace {

// ICU counts the work it does for a text in steps of about 10,000 decisions.
// An ordinary expression needs a few decisions for each character.
constexpr int32_t kStepsPerText = 100;
constexpr size_t kCharactersPerStep = 500;
constexpr int kMaxTimeouts = 8;

// What ICU rejects: longer texts wouldn't fit its indices.
constexpr size_t kMaxLength = INT32_MAX / 2;

bool IsPlaceholder(char16_t character) {
  return character == u'\0' || character >= u'\uFFFE';
}

}  // namespace

void RegexDeleter::operator()(URegularExpression* regex) const {
  uregex_close(regex);
}

// static
scoped_refptr<RegexPattern> RegexPattern::Create(std::u16string_view pattern,
                                                 bool case_sensitive) {
  if (pattern.empty() || pattern.size() > kMaxLength) {
    return nullptr;
  }
  UErrorCode status = U_ZERO_ERROR;
  std::unique_ptr<URegularExpression, RegexDeleter> regex(uregex_open(
      pattern.data(), base::checked_cast<int32_t>(pattern.size()),
      UREGEX_MULTILINE | (case_sensitive ? 0 : UREGEX_CASE_INSENSITIVE),
      nullptr, &status));
  if (U_FAILURE(status) || !regex) {
    return nullptr;
  }
  return base::WrapRefCounted(new RegexPattern(std::move(regex)));
}

RegexPattern::RegexPattern(
    std::unique_ptr<URegularExpression, RegexDeleter> regex)
    : regex_(std::move(regex)) {}

RegexPattern::~RegexPattern() = default;

RegexSearcher::RegexSearcher(scoped_refptr<RegexPattern> pattern)
    : pattern_(std::move(pattern)), regex_([&] {
        CHECK(pattern_);
        // The compiled form is shared, and only the search's state is new.
        UErrorCode status = U_ZERO_ERROR;
        auto* regex = uregex_clone(pattern_->regex_.get(), &status);
        CHECK(U_SUCCESS(status) && regex);
        return regex;
      }()) {}

RegexSearcher::~RegexSearcher() = default;

void RegexSearcher::SetText(std::u16string_view text) {
  text_ = text;
  done_ = true;
  if (text.empty() || text.size() > kMaxLength ||
      pattern_->timeouts_.load(std::memory_order_relaxed) >= kMaxTimeouts) {
    return;
  }
  UErrorCode status = U_ZERO_ERROR;
  uregex_setText(regex_.get(), text.data(),
                 base::checked_cast<int32_t>(text.size()), &status);
  uregex_setTimeLimit(regex_.get(),
                      kStepsPerText + base::checked_cast<int32_t>(
                                          text.size() / kCharactersPerStep),
                      &status);
  done_ = U_FAILURE(status);
}

void RegexSearcher::SetOffset(size_t offset) {
  // Texts that SetText() refused stay unsearched.
  if (text_.empty() || text_.size() > kMaxLength || offset > text_.size() ||
      pattern_->timeouts_.load(std::memory_order_relaxed) >= kMaxTimeouts) {
    done_ = true;
    return;
  }
  UErrorCode status = U_ZERO_ERROR;
  uregex_reset(regex_.get(), base::checked_cast<int32_t>(offset), &status);
  done_ = U_FAILURE(status);
}

std::optional<RegexSearcher::Match> RegexSearcher::Next() {
  while (!done_) {
    UErrorCode status = U_ZERO_ERROR;
    if (!uregex_findNext(regex_.get(), &status)) {
      done_ = true;
      if (status == U_REGEX_TIME_OUT) {
        pattern_->timeouts_.fetch_add(1, std::memory_order_relaxed);
      }
      break;
    }
    auto start = base::checked_cast<size_t>(
        uregex_start(regex_.get(), /*groupNum=*/0, &status));
    auto end = base::checked_cast<size_t>(
        uregex_end(regex_.get(), /*groupNum=*/0, &status));
    if (U_FAILURE(status)) {
      done_ = true;
      break;
    }
    while (start < end && IsPlaceholder(text_[start])) {
      ++start;
    }
    while (start < end && IsPlaceholder(text_[end - 1])) {
      --end;
    }
    if (start < end) {
      return Match{.start = start, .length = end - start};
    }
  }
  return std::nullopt;
}

}  // namespace base::i18n
