#include "backlight.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QSocketNotifier>
#include <algorithm>
#include <libudev.h>
#include <optional>
#include <sys/stat.h>
#include <utility>

namespace HyprShelld {
namespace {
const QString loginService = QStringLiteral("org.freedesktop.login1");
// ACPI video can apply its own brightness step 100 ms after reporting the key.
constexpr int keyWindowMs = 200;

QByteArray attribute(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.read(64).trimmed();
}

std::optional<uint> unsignedAttribute(const QString &path)
{
    const auto value = attribute(path);
    bool ok = false;
    const auto number = value.toUInt(&ok);
    if (!ok || value.front() < '0' || value.front() > '9')
        return std::nullopt;
    return number;
}

struct Reading {
    QString name;
    quint64 inode = 0;
    uint maximum = 0;
    uint level = 0;
    uint requested = 0;
    int percent = 0;
    int priority = 0;
};

Reading panelReading(const QString &directory)
{
    Reading best;
    const QDir devices(directory);
    for (const auto &name : devices.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString path = devices.filePath(name);
        // The kernel ABI prefers firmware, then platform, then raw interfaces.
        const auto type = attribute(path + "/type");
        const int priority = type == "firmware" ? 3 : type == "platform" ? 2 : type == "raw" ? 1 : 0;
        if (priority <= best.priority)
            continue;

        const auto maximum = unsignedAttribute(path + "/max_brightness");
        const auto requested = unsignedAttribute(path + "/brightness");
        if (!maximum || !*maximum || !requested || *requested > *maximum)
            continue;
        const QString actualPath = path + "/actual_brightness";
        const auto level = QFileInfo::exists(actualPath) ? unsignedAttribute(actualPath) : requested;
        struct stat device {};
        if (!level || *level > *maximum || ::stat(QFile::encodeName(path).constData(), &device) != 0)
            continue;
        // Reserve the slider endpoints for a fully off or fully lit panel.
        const int percent = *level == 0 ? 0 : *level == *maximum ? 100
            : qBound(1, qRound(100.0 * *level / *maximum), 99);
        best = {name, device.st_ino, *maximum, *level, *requested, percent, priority};
    }
    return best;
}
}

Backlight::Backlight(QObject *parent)
    : Backlight(QDBusConnection::systemBus(), QStringLiteral("/sys/class/backlight"), parent)
{
}

Backlight::Backlight(QDBusConnection bus, QString classDirectory, QObject *parent)
    : QObject(parent), bus_(std::move(bus)), classDirectory_(std::move(classDirectory))
{
    service_.setConnection(bus_);
    service_.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(&service_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        if (active_ && owner_ != owner) {
            owner_ = owner;
            refresh(true);
        }
    });
    const auto update = [this] { refresh(); };
    connect(&files_, &QFileSystemWatcher::directoryChanged, this, update);
    connect(&files_, &QFileSystemWatcher::fileChanged, this, update);
    // Some sysfs drivers do not deliver filesystem notifications for hotkeys.
    timer_.setInterval(1000);
    connect(&timer_, &QTimer::timeout, this, update);
    clock_.start();
    keyTimer_.setSingleShot(true);
    keyTimer_.setTimerType(Qt::PreciseTimer);
    connect(&keyTimer_, &QTimer::timeout, this, &Backlight::applyKeys);
}

Backlight::~Backlight()
{
    delete notifier_;
    udev_monitor_unref(monitor_);
    udev_unref(udev_);
}

void Backlight::setKeyMonitor(bool monitor)
{
    if (keyMonitor_ == monitor)
        return;
    keyMonitor_ = monitor;
    clearKeys();
    if (active_ && !monitor)
        timer_.start();
    else
        timer_.stop();
    updateMonitor();
    emit keyMonitorChanged();
}

void Backlight::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    if (active) {
        service_.addWatchedService(loginService);
        owner_ = bus_.interface() ? bus_.interface()->serviceOwner(loginService).value() : QString{};
        if (!keyMonitor_)
            timer_.start();
    } else {
        timer_.stop();
        service_.removeWatchedService(loginService);
        owner_.clear();
    }
    refresh(true);
    emit activeChanged();
}

void Backlight::updateWatches()
{
    QStringList paths;
    if (active_ && QFileInfo::exists(classDirectory_))
        paths << classDirectory_;
    if (available()) {
        const QString dir = QDir(classDirectory_).filePath(device_);
        paths << dir << dir + "/brightness";
        if (QFileInfo::exists(dir + "/actual_brightness"))
            paths << dir + "/actual_brightness";
    }

    const QStringList watched = files_.directories() + files_.files();
    for (const auto &path : watched)
        if (!paths.contains(path))
            files_.removePath(path);
    for (const auto &path : paths)
        if (!watched.contains(path))
            files_.addPath(path);
}

void Backlight::refresh(bool newLifetime)
{
    const auto reading = active_ && !owner_.isEmpty() ? panelReading(classDirectory_) : Reading{};
    if (!busy_ && clock_.elapsed() > readbackUntil_)
        writtenLevel_.reset();
    const bool replaced = newLifetime || reading.name != device_ || reading.inode != inode_ || reading.maximum != maximum_;
    const bool changedLevel = reading.percent != percent_;
    if (replaced) {
        ++revision_;
        busy_ = false;
        error_.clear();
        clearKeys();
    } else if (keyMonitor_ && reading.level != level_) {
        const bool own = writtenLevel_ && (reading.level == *writtenLevel_ || reading.requested == *writtenLevel_);
        observeMovement(reading.level > level_ ? 1 : -1, reading.level, own ? Source::OwnWrite : Source::Unattributed);
        if (writtenLevel_ && reading.level == *writtenLevel_)
            writtenLevel_.reset();
    }
    device_ = reading.name;
    inode_ = reading.inode;
    maximum_ = reading.maximum;
    level_ = reading.level;
    percent_ = reading.percent;
    updateWatches();
    if (replaced)
        updateMonitor();
    if (replaced || changedLevel)
        emit changed();
}

int Backlight::stepPercent() const
{
    return maximum_ ? qMax(1, qRound(100.0 / maximum_)) : 1;
}

void Backlight::setPercent(int value)
{
    if (!available() || busy_ || value < 0 || value > 100)
        return;
    const auto generation = revision_;
    refresh();
    if (generation != revision_ || value == percent_)
        return;
    // A nonzero request should leave at least one hardware step of light.
    const uint level = value == 0 ? 0 : qMax(1U, uint((quint64(maximum_) * uint(value) + 50) / 100));
    writeLevel(level);
}

void Backlight::writeLevel(uint level)
{
    const auto generation = revision_;
    // "auto" resolves a session member, or the graphical session of a user service.
    auto call = QDBusMessage::createMethodCall(owner_, QStringLiteral("/org/freedesktop/login1/session/auto"),
                                              QStringLiteral("org.freedesktop.login1.Session"), QStringLiteral("SetBrightness"));
    call << QStringLiteral("backlight") << device_ << level;
    busy_ = true;
    error_.clear();
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, generation] {
        watch->deleteLater();
        if (revision_ != generation)
            return;
        const QDBusPendingReply<> reply = *watch;
        busy_ = false;
        if (reply.isError()) {
            error_ = tr("Could not change display brightness: %1").arg(reply.error().message());
            clearKeys();
        }
        refresh();
        emit changed();
        scheduleKeys();
    });
    emit changed();
}

void Backlight::clearKeys()
{
    keyTimer_.stop();
    keys_.clear();
    movements_.clear();
    writtenLevel_.reset();
}

void Backlight::updateMonitor()
{
    if (notifier_) {
        notifier_->setEnabled(false);
        notifier_->deleteLater();
        notifier_ = nullptr;
    }
    monitor_ = udev_monitor_unref(monitor_);
    udev_ = udev_unref(udev_);
    if (!keyMonitor_ || !active_ || !available())
        return;
    udev_ = udev_new();
    if (!udev_)
        return;
    monitor_ = udev_monitor_new_from_netlink(udev_, "kernel");
    if (!monitor_)
        return;
    if (udev_monitor_filter_add_match_subsystem_devtype(monitor_, "backlight", nullptr) < 0
        || udev_monitor_enable_receiving(monitor_) < 0) {
        monitor_ = udev_monitor_unref(monitor_);
        return;
    }
    notifier_ = new QSocketNotifier(udev_monitor_get_fd(monitor_), QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, &Backlight::receiveEvents);
}

void Backlight::receiveEvents()
{
    while (monitor_) {
        auto *event = udev_monitor_receive_device(monitor_);
        if (!event)
            break;
        if (qstrcmp(udev_device_get_action(event), "change") == 0
            && qstrcmp(udev_device_get_subsystem(event), "backlight") == 0) {
            kernelChange(QString::fromLocal8Bit(udev_device_get_syspath(event)), udev_device_get_property_value(event, "SOURCE"));
        }
        udev_device_unref(event);
    }
}

void Backlight::pruneMovements()
{
    const qint64 earliest = keys_.isEmpty() ? clock_.elapsed() : keys_.front().time;
    movements_.removeIf([earliest](const Movement &movement) { return movement.time < earliest - keyWindowMs; });
}

void Backlight::kernelChange(const QString &syspath, QByteArrayView tag)
{
    if (!keyMonitor_ || !active_ || !available() || (tag != "hotkey" && tag != "sysfs"))
        return;
    if (syspath.isEmpty() || syspath != QFileInfo(QDir(classDirectory_).filePath(device_)).canonicalFilePath())
        return;
    const auto generation = revision_;
    refresh();
    if (generation != revision_)
        return;
    pruneMovements();
    const auto source = tag == "hotkey" ? Source::Hotkey : Source::Sysfs;
    const auto now = clock_.elapsed();
    // An inotify sample may already have seen this update. Classify that
    // sample instead of counting the same change through both interfaces.
    const auto sample = std::find_if(movements_.rbegin(), movements_.rend(), [&](const Movement &movement) {
        return (movement.source == Source::Unattributed || (source == Source::Sysfs && movement.source == Source::OwnWrite))
            && movement.level == level_ && now - movement.time <= keyWindowMs;
    });
    if (sample != movements_.rend())
        sample->source = source;
    else
        movements_.append({0, now, level_, source});
}

void Backlight::observeMovement(int direction, uint level, Source source)
{
    pruneMovements();
    const auto now = clock_.elapsed();
    const auto event = std::find_if(movements_.rbegin(), movements_.rend(), [&](const Movement &movement) {
        return movement.direction == 0 && movement.level == level_ && now - movement.time <= keyWindowMs;
    });
    if (event != movements_.rend()) {
        event->direction = direction;
        event->level = level;
    } else {
        movements_.append({direction, now, level, source});
    }
}

void Backlight::handleKey(int direction)
{
    if (!active_ || !keyMonitor_ || (direction != 1 && direction != -1))
        return;
    refresh();
    if (!available())
        return;
    pruneMovements();
    keys_.append({direction, clock_.elapsed()});
    scheduleKeys();
}

void Backlight::scheduleKeys()
{
    if (busy_ || keys_.isEmpty()) {
        keyTimer_.stop();
        return;
    }
    qint64 due = keys_.front().time + keyWindowMs;
    if (writtenLevel_)
        due = std::max(due, readbackUntil_);
    keyTimer_.start(int(std::max<qint64>(0, due - clock_.elapsed())));
}

void Backlight::applyKeys()
{
    receiveEvents();
    refresh();
    if (!available() || busy_ || keys_.isEmpty())
        return;
    const qint64 now = clock_.elapsed();
    const qint64 increment = std::max<quint64>(1, (quint64(maximum_) + 10) / 20);
    qint64 target = level_;
    while (!keys_.isEmpty() && keys_.front().time + keyWindowMs <= now) {
        const auto step = keys_.takeFirst();
        const auto handled = std::find_if(movements_.begin(), movements_.end(), [&](const Movement &movement) {
            if (movement.used || qAbs(movement.time - step.time) > keyWindowMs)
                return false;
            return (movement.source == Source::Hotkey && (movement.direction == 0 || movement.direction == step.direction))
                || (movement.source == Source::Unattributed && movement.direction == step.direction);
        });
        if (handled != movements_.end()) {
            handled->used = true;
            continue;
        }
        if (step.direction > 0)
            target = std::min<qint64>(maximum_, target + increment);
        else if (target > 0)
            target = std::max<qint64>(1, target - increment);
    }
    if (target != level_) {
        writtenLevel_ = uint(target);
        readbackUntil_ = now + keyWindowMs;
        writeLevel(uint(target));
    }
    scheduleKeys();
}

} // namespace HyprShelld
