#include "backlight.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <optional>
#include <sys/stat.h>
#include <utility>

namespace HyprShelld {
namespace {
const QString loginService = QStringLiteral("org.freedesktop.login1");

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
        best = {name, device.st_ino, *maximum, percent, priority};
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
}

void Backlight::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    if (active) {
        service_.addWatchedService(loginService);
        owner_ = bus_.interface() ? bus_.interface()->serviceOwner(loginService).value() : QString{};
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
    const bool replaced = newLifetime || reading.name != device_ || reading.inode != inode_ || reading.maximum != maximum_;
    const bool changedLevel = reading.percent != percent_;
    if (replaced) {
        ++revision_;
        busy_ = false;
        error_.clear();
    }
    device_ = reading.name;
    inode_ = reading.inode;
    maximum_ = reading.maximum;
    percent_ = reading.percent;
    updateWatches();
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
        if (reply.isError())
            error_ = tr("Could not change display brightness: %1").arg(reply.error().message());
        refresh();
        emit changed();
    });
    emit changed();
}

} // namespace HyprShelld
