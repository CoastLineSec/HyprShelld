#include "wall_clock_timer.h"

#include <QFileInfo>
#include <QPointer>
#include <QSocketNotifier>
#include <QTimeZone>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <ctime>
#include <limits>
#include <sys/timerfd.h>
#include <unistd.h>

namespace HyprShelld {

WallClockTimer::WallClockTimer(QObject *parent, const QString &zoneFile)
    : QObject(parent), zoneFile_(zoneFile)
{
    fallback_.setSingleShot(true);
    fallback_.setTimerType(Qt::PreciseTimer);
    connect(&fallback_, &QTimer::timeout, this, &WallClockTimer::wake);
    connect(&watcher_, &QFileSystemWatcher::fileChanged, this, &WallClockTimer::zoneChanged);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this] {
        // The file watch follows a symlink to the old zone. Also observe
        // replacement of the link itself, ignoring unrelated directory edits.
        const QFileInfo file(zoneFile_);
        if (file.symLinkTarget() != zoneTarget_ || (watcher_.files().isEmpty() && file.exists()))
            zoneChanged();
    });
}

WallClockTimer::~WallClockTimer()
{
    stop();
}

QDateTime WallClockTimer::now()
{
    // LocalTime would resolve an earlier sample using the new zone after travel.
    return QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone::systemTimeZone());
}

void WallClockTimer::watchZone()
{
    if (watcher_.directories().isEmpty())
        watcher_.addPath(QFileInfo(zoneFile_).absolutePath());
    if (watcher_.files().isEmpty()) {
        zoneTarget_ = QFileInfo(zoneFile_).symLinkTarget();
        watcher_.addPath(zoneFile_);
    }
}

void WallClockTimer::zoneChanged()
{
    if (!active_) return;
    const auto files = watcher_.files();
    if (!files.isEmpty()) watcher_.removePaths(files);
    tzset();
    wake();
}

void WallClockTimer::start(int delayMs)
{
    startAt(QDateTime::currentMSecsSinceEpoch() + delayMs);
}

void WallClockTimer::startAt(qint64 epochMs)
{
    active_ = true;
    watchZone();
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
                if (result >= 0 || errno == ECANCELED) wake();
            });
        }
    }
    if (fd_ >= 0 && epochMs > 0) {
        itimerspec timer{};
        timer.it_value.tv_sec = epochMs / 1000;
        timer.it_value.tv_nsec = (epochMs % 1000) * 1000000;
        // Realtime advances over suspend. A discontinuous clock change
        // cancels even a deadline that is now far in the future.
        if (timerfd_settime(fd_, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET, &timer, nullptr) == 0) {
            fallback_.stop();
            return;
        }
        if (errno == ECANCELED) {
            // Rearming can consume an unread cancellation. Recheck once.
            fallback_.start(0);
            return;
        }
    }
    const auto remaining = epochMs - QDateTime::currentMSecsSinceEpoch();
    fallback_.start(int(std::clamp<qint64>(remaining, 0, std::numeric_limits<int>::max())));
}

void WallClockTimer::wake()
{
    if (!active_) return;
    active_ = false;
    QPointer<WallClockTimer> guard(this);
    emit timeout();
    if (guard && !active_) stop();
}

void WallClockTimer::stop()
{
    active_ = false;
    fallback_.stop();
    delete notifier_;
    notifier_ = nullptr;
    if (fd_ >= 0) close(fd_);
    fd_ = -1;
    const auto files = watcher_.files();
    if (!files.isEmpty()) watcher_.removePaths(files);
    const auto directories = watcher_.directories();
    if (!directories.isEmpty()) watcher_.removePaths(directories);
}

} // namespace HyprShelld
