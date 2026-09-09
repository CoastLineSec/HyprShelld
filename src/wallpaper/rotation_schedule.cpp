#include "rotation_schedule.h"
#include <QTimeZone>

namespace HyprShelld {
QDateTime WallpaperRotationSchedule::nextDaily(const QDateTime &now) const {
    auto date = now.date();
    if (lastDailyDate_.isValid() && date <= lastDailyDate_) date = lastDailyDate_.addDays(1);
    for (int attempt = 0; attempt < 3; ++attempt, date = date.addDays(1)) {
        // Match the shared appearance scheduler: gaps move forward by the gap;
        // folds select the first occurrence, once per local calendar date.
        const QDateTime boundary(date, dailyTime_, now.timeZone(),
            QDateTime::TransitionResolution::RelativeToBefore);
        if (boundary.isValid() && boundary > now) return boundary;
    }
    return {};
}
void WallpaperRotationSchedule::reschedule(const QDateTime &now) {
    next_ = schedule_ == "daily" ? nextDaily(now) : now.addSecs(qint64(intervalMinutes_) * 60);
}
void WallpaperRotationSchedule::configure(const QString &schedule, int intervalMinutes,
        const QTime &dailyTime, bool paused, const QDateTime &now) {
    const bool changed = schedule_ != schedule || intervalMinutes_ != intervalMinutes || dailyTime_ != dailyTime;
    schedule_ = schedule;
    intervalMinutes_ = intervalMinutes;
    dailyTime_ = dailyTime;
    paused_ = paused;
    if (changed || !next_.isValid()) {
        lastDailyDate_ = {};
        previousNow_ = now;
        reschedule(now);
    }
}
bool WallpaperRotationSchedule::evaluate(const QDateTime &now) {
    if (!now.isValid() || schedule_.isEmpty()) return false;
    const bool backwards = previousNow_.isValid() && now < previousNow_;
    const bool timezoneChanged = previousNow_.isValid() && previousNow_.timeZone() != now.timeZone();
    previousNow_ = now;
    if (backwards || (schedule_ == "daily" && timezoneChanged)) {
        // A changed local timezone establishes the next local occurrence. A
        // backward clock correction never repeats an already consumed day.
        reschedule(now);
        return false;
    }
    if (paused_ || !next_.isValid() || now < next_) return false;
    if (schedule_ == "daily") {
        const QDateTime today(now.date(), dailyTime_, now.timeZone(),
            QDateTime::TransitionResolution::RelativeToBefore);
        lastDailyDate_ = today <= now ? now.date() : now.date().addDays(-1);
    }
    reschedule(now);
    return true;
}
void WallpaperRotationSchedule::manuallyAdvanced(const QDateTime &now) {
    previousNow_ = now;
    reschedule(now);
}
}
