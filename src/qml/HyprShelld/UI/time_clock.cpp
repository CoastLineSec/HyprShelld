#include "time_clock.h"

#include <QCoreApplication>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QPointer>
#include <QSocketNotifier>
#include <QTimer>
#include <QTimeZone>

#include <cerrno>
#include <cstdint>
#include <ctime>
#include <sys/timerfd.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

QDateTime wallTime()
{
    return QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone::systemTimeZone());
}

} // namespace

// Every TimeClock is a demand handle for this process-local source. It has no
// periodic work or filesystem watches while all presentation consumers stop.
class TimeTicker : public QObject {
public:
    explicit TimeTicker(QObject *parent) : QObject(parent)
    {
        fallback_.setSingleShot(true);
        fallback_.setTimerType(Qt::PreciseTimer);
        connect(&fallback_, &QTimer::timeout, this, [this] { refresh(); });
        connect(&zoneWatcher_, &QFileSystemWatcher::fileChanged, this,
                [this] { zoneChanged(); });
        connect(&zoneWatcher_, &QFileSystemWatcher::directoryChanged, this,
                [this] { zoneChanged(); });
        if (auto *application = qobject_cast<QGuiApplication *>(parent)) {
            connect(application, &QGuiApplication::applicationStateChanged, this,
                    [this] { if (!consumers_.isEmpty()) refresh(); });
        }
    }

    ~TimeTicker() override { stop(); }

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
            stop();
        else
            arm();
    }

    void refresh()
    {
        const auto current = wallTime();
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
        if (zoneWatcher_.directories().isEmpty())
            zoneWatcher_.addPath(QStringLiteral("/etc"));
        if (zoneWatcher_.files().isEmpty())
            zoneWatcher_.addPath(QStringLiteral("/etc/localtime"));

        if (fd_ < 0) {
            fd_ = timerfd_create(CLOCK_REALTIME, TFD_NONBLOCK | TFD_CLOEXEC);
            if (fd_ >= 0) {
                notifier_ = new QSocketNotifier(fd_, QSocketNotifier::Read, this);
                connect(notifier_, &QSocketNotifier::activated, this, [this] {
                    std::uint64_t expirations;
                    ssize_t result;
                    do {
                        result = read(fd_, &expirations, sizeof(expirations));
                    } while (result < 0 && errno == EINTR);
                    if (result >= 0 || errno == ECANCELED)
                        refresh();
                });
            }
        }

        const auto now = QDateTime::currentMSecsSinceEpoch();
        const auto delay = TimeClock::millisecondsToBoundary(now, seconds);
        if (fd_ >= 0) {
            const auto deadline = now + delay;
            itimerspec timer{};
            timer.it_value.tv_sec = deadline / 1000;
            timer.it_value.tv_nsec = (deadline % 1000) * 1000000;
            // Realtime deadlines expire across suspend; clock steps cancel
            // the wait. Both paths re-read wall time instead of adding ticks.
            const int result = timerfd_settime(
                fd_, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &timer, nullptr);
            // Linux also rearms successfully when this call reports an
            // unread clock-step cancellation from the previous deadline.
            const bool canceled = result < 0 && errno == ECANCELED;
            if (result == 0 || canceled) {
                fallback_.stop();
                if (canceled)
                    QMetaObject::invokeMethod(this, [this] { refresh(); },
                                              Qt::QueuedConnection);
                return;
            }
        }
        fallback_.start(delay);
    }

private:
    void zoneChanged()
    {
        const auto files = zoneWatcher_.files();
        if (!files.isEmpty())
            zoneWatcher_.removePaths(files);
        tzset();
        refresh();
    }

    void stop()
    {
        fallback_.stop();
        delete notifier_;
        notifier_ = nullptr;
        if (fd_ >= 0)
            close(fd_);
        fd_ = -1;
        const auto files = zoneWatcher_.files();
        if (!files.isEmpty())
            zoneWatcher_.removePaths(files);
        const auto directories = zoneWatcher_.directories();
        if (!directories.isEmpty())
            zoneWatcher_.removePaths(directories);
    }

    QList<QPointer<TimeClock>> consumers_;
    QTimer fallback_;
    QFileSystemWatcher zoneWatcher_;
    QSocketNotifier *notifier_ = nullptr;
    int fd_ = -1;
};

TimeClock::TimeClock(QObject *parent)
    : QObject(parent), ticker_(TimeTicker::instance()), now_(wallTime())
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
    if (running_)
        ticker_->arm();
    emit secondsChanged();
}

void TimeClock::refresh()
{
    if (running_)
        ticker_->refresh();
    else
        publish(wallTime());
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
