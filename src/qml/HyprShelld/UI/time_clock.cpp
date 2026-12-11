#include "time_clock.h"

#include "time/wall_clock_timer.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QPointer>
#include <QTimeZone>

namespace HyprShelld {

// Every TimeClock is a demand handle for this process-local source. It has no
// periodic work or filesystem watches while all presentation consumers stop.
class TimeTicker : public QObject {
public:
    explicit TimeTicker(QObject *parent) : QObject(parent), timer_(this)
    {
        connect(&timer_, &WallClockTimer::timeout, this, [this] { refresh(); });
        if (auto *application = qobject_cast<QGuiApplication *>(parent)) {
            connect(application, &QGuiApplication::applicationStateChanged, this,
                    [this] { if (!consumers_.isEmpty()) refresh(); });
        }
    }

    static TimeTicker *instance()
    {
        static QPointer<TimeTicker> ticker;
        if (!ticker)
            ticker = new TimeTicker(QCoreApplication::instance());
        return ticker;
    }

    void add(TimeClock *clock)
    {
        if (!consumers_.contains(clock))
            consumers_.append(clock);
        refresh();
    }

    void remove(TimeClock *clock)
    {
        consumers_.removeAll(clock);
        if (consumers_.isEmpty())
            timer_.stop();
        else
            arm();
    }

    void refresh()
    {
        const auto current = WallClockTimer::now();
        // Notification handlers may remove or destroy consumers synchronously.
        const auto consumers = consumers_;
        for (const auto &clock : consumers) {
            if (clock && clock->running())
                clock->publish(current);
        }
        arm();
    }

    void arm()
    {
        if (consumers_.isEmpty())
            return;
        bool seconds = false;
        for (const auto &clock : consumers_) {
            if (clock && clock->seconds()) {
                seconds = true;
                break;
            }
        }
        const auto now = QDateTime::currentMSecsSinceEpoch();
        timer_.startAt(now + TimeClock::millisecondsToBoundary(now, seconds));
    }

private:
    QList<QPointer<TimeClock>> consumers_;
    WallClockTimer timer_;
};

TimeClock::TimeClock(QObject *parent)
    : QObject(parent), ticker_(TimeTicker::instance()), now_(WallClockTimer::now())
{
}

TimeClock::~TimeClock()
{
    if (running_ && ticker_)
        ticker_->remove(this);
}

void TimeClock::setRunning(bool value)
{
    if (value == running_)
        return;
    running_ = value;
    if (running_)
        ticker_->add(this);
    else
        ticker_->remove(this);
    emit runningChanged();
}

void TimeClock::setSeconds(bool value)
{
    if (value == seconds_)
        return;
    seconds_ = value;
    if (running_) {
        if (seconds_)
            ticker_->refresh();
        else
            ticker_->arm();
    }
    emit secondsChanged();
}

void TimeClock::refresh()
{
    if (running_)
        ticker_->refresh();
    else
        publish(WallClockTimer::now());
}

void TimeClock::publish(const QDateTime &value)
{
    // QDateTime equality compares the instant, so explicitly include zone
    // identity/offset to invalidate bindings after a zone-only change.
    if (now_ == value && now_.timeZone() == value.timeZone()
        && now_.offsetFromUtc() == value.offsetFromUtc())
        return;
    now_ = value;
    emit nowChanged();
}

int TimeClock::millisecondsToBoundary(qint64 epochMilliseconds, bool seconds)
{
    const int interval = seconds ? 1000 : 60000;
    const auto phase = (epochMilliseconds % interval + interval) % interval;
    return interval - static_cast<int>(phase);
}

} // namespace HyprShelld
