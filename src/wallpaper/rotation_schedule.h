#pragma once
#include <QDateTime>
#include <QString>

namespace HyprShelld {
// Calendar/clock policy only. The caller supplies time and performs at most one
// change for each true result; missed intervals are never queued or replayed.
class WallpaperRotationSchedule final {
public:
    void configure(const QString &schedule, int intervalMinutes, const QTime &dailyTime,
                   bool paused, const QDateTime &now);
    bool evaluate(const QDateTime &now);
    void manuallyAdvanced(const QDateTime &now);
    QDateTime nextChange() const { return paused_ ? QDateTime{} : next_; }
private:
    QDateTime nextDaily(const QDateTime &now) const;
    void reschedule(const QDateTime &now);
    QString schedule_;
    int intervalMinutes_ = 5;
    QTime dailyTime_ = QTime(9, 0);
    bool paused_ = false;
    QDateTime next_;
    QDateTime previousNow_;
    QDate lastDailyDate_;
};
}
