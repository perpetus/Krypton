// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#ifndef CHROME_BROWSER_WIN_KRYPTON_UPDATE_SCHEDULE_H_
#define CHROME_BROWSER_WIN_KRYPTON_UPDATE_SCHEDULE_H_

#include "base/time/time.h"
#include "base/values.h"

namespace krypton {

// When the browser looks for updates. Every time is wall-clock time, so a
// restart or a sleeping computer doesn't shift it. Random offsets keep
// installations from asking at the same moment.
class UpdateSchedule {
 public:
  // The longest a server may ask the browser to stay away.
  static constexpr base::TimeDelta kLongestRetryAfter = base::Hours(6);

  UpdateSchedule();
  explicit UpdateSchedule(const base::DictValue& saved);
  UpdateSchedule(const UpdateSchedule&);
  UpdateSchedule& operator=(const UpdateSchedule&);
  ~UpdateSchedule();

  void SaveTo(base::DictValue& target) const;

  // The time of the check to arm after the browser started.
  base::Time AfterStartup(base::Time now) const;

  // The time to use instead of `due`, a check armed earlier, once the browser
  // can check again: `due` itself, or a moment soon when `due` was missed.
  base::Time AfterPause(base::Time due, base::Time now) const;

  // Both return the time of the next check.
  base::Time RecordSuccess(base::Time now);
  // `earliest_retry` is the latest time a server asked to wait for, or null.
  base::Time RecordFailure(base::Time now, base::Time earliest_retry);

  // True before about one failure a day while every check fails.
  bool IsFailingForLong() const;

 private:
  // True when the clock was set back past the last successful check.
  bool SuccessIsInFuture(base::Time now) const;

  base::Time last_success_;
  base::Time next_check_;
  // Set while checks fail, together with the number of failures in a row.
  base::Time retry_at_;
  int failures_ = 0;
};

}  // namespace krypton

#endif  // CHROME_BROWSER_WIN_KRYPTON_UPDATE_SCHEDULE_H_
