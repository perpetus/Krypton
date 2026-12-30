// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_schedule.h"

#include <algorithm>

#include "base/json/values_util.h"
#include "base/numerics/clamped_math.h"
#include "base/rand_util.h"

namespace krypton {
namespace {

constexpr base::TimeDelta kPeriod = base::Hours(6);
constexpr base::TimeDelta kPeriodSpread = base::Minutes(30);
constexpr base::TimeDelta kLongestTriggerDelay = base::Minutes(5);
// A browser started again this soon after a check doesn't check again.
constexpr base::TimeDelta kRecentCheck = base::Minutes(30);
constexpr base::TimeDelta kFirstRetry = base::Minutes(10);
constexpr base::TimeDelta kLongestRetry = base::Hours(6);
// The waits between this many failures add up to about a day.
constexpr int kFailuresPerDay = 8;

constexpr char kLastSuccess[] = "last_success";
constexpr char kNextCheck[] = "next_check";
constexpr char kRetryAt[] = "retry_at";
constexpr char kFailures[] = "failures";

// Every millisecond from `from` through `to` is equally likely.
base::TimeDelta RandomBetween(base::TimeDelta from, base::TimeDelta to) {
  const auto range = static_cast<uint64_t>((to - from).InMilliseconds()) + 1;
  return from +
         base::Milliseconds(static_cast<int64_t>(base::RandGenerator(range)));
}

base::TimeDelta TriggerDelay() {
  return RandomBetween(base::TimeDelta(), kLongestTriggerDelay);
}

}  // namespace

UpdateSchedule::UpdateSchedule() = default;

UpdateSchedule::UpdateSchedule(const base::DictValue& saved)
    : last_success_(
          base::ValueToTime(saved.Find(kLastSuccess)).value_or(base::Time())),
      next_check_(
          base::ValueToTime(saved.Find(kNextCheck)).value_or(base::Time())),
      retry_at_(base::ValueToTime(saved.Find(kRetryAt)).value_or(base::Time())),
      failures_(std::max(saved.FindInt(kFailures).value_or(0), 0)) {}

UpdateSchedule::UpdateSchedule(const UpdateSchedule&) = default;
UpdateSchedule& UpdateSchedule::operator=(const UpdateSchedule&) = default;
UpdateSchedule::~UpdateSchedule() = default;

void UpdateSchedule::SaveTo(base::DictValue& target) const {
  target.Set(kLastSuccess, base::TimeToValue(last_success_));
  target.Set(kNextCheck, base::TimeToValue(next_check_));
  target.Set(kRetryAt, base::TimeToValue(retry_at_));
  target.Set(kFailures, failures_);
}

base::Time UpdateSchedule::AfterStartup(base::Time now) const {
  if (failures_ > 0 && !retry_at_.is_null()) {
    // A retry further away than any that can be drawn means the clock changed.
    return retry_at_ > now && retry_at_ <= now + kLongestRetry
               ? retry_at_
               : now + TriggerDelay();
  }
  const bool recent = !last_success_.is_null() && !SuccessIsInFuture(now) &&
                      now - last_success_ < kRecentCheck;
  if (recent && next_check_ > now &&
      next_check_ <= last_success_ + kPeriod + kPeriodSpread) {
    return next_check_;
  }
  return now + TriggerDelay();
}

base::Time UpdateSchedule::AfterPause(base::Time due, base::Time now) const {
  return due > now && !SuccessIsInFuture(now) ? due : now + TriggerDelay();
}

base::Time UpdateSchedule::RecordSuccess(base::Time now) {
  last_success_ = now;
  next_check_ =
      now + RandomBetween(kPeriod - kPeriodSpread, kPeriod + kPeriodSpread);
  retry_at_ = base::Time();
  failures_ = 0;
  return next_check_;
}

base::Time UpdateSchedule::RecordFailure(base::Time now,
                                         base::Time earliest_retry) {
  failures_ = base::ClampAdd(failures_, 1);
  const base::TimeDelta longest = std::min(
      kFirstRetry * (int64_t{1} << std::min(failures_ - 1, 10)), kLongestRetry);
  retry_at_ =
      std::max(now + RandomBetween(longest / 2, longest), earliest_retry);
  return retry_at_;
}

bool UpdateSchedule::IsFailingForLong() const {
  return failures_ % kFailuresPerDay == kFailuresPerDay - 1;
}

bool UpdateSchedule::SuccessIsInFuture(base::Time now) const {
  return !last_success_.is_null() && last_success_ > now;
}

}  // namespace krypton
