#include "battery_warnings.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <utility>

namespace HyprShelld {
namespace {
const QString notificationsName = QStringLiteral("org.freedesktop.Notifications");
}

// A runtime directory can outlive a login. A new bus starts a new session.
QString BatteryWarnings::runtimeFile(const QDBusConnection &session)
{
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty())
        return {};
    const auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetId"));
    const auto reply = session.call(request, QDBus::Block, 1000);
    const auto id = reply.arguments().value(0).toString().toLatin1();
    if (reply.type() != QDBusMessage::ReplyMessage || id.size() != 32 || QByteArray::fromHex(id).toHex() != id)
        return {};
    return QDir(runtime).filePath(QStringLiteral("hyprshelld/battery-warning-") + QString::fromLatin1(id));
}

BatteryWarnings::BatteryWarnings(QDBusConnection system, QDBusConnection notifications, QString runtimeFile)
    : device_(std::move(system)), notifications_(std::move(notifications)),
      watcher_(notificationsName, notifications_, QDBusServiceWatcher::WatchForOwnerChange),
      file_(std::move(runtimeFile))
{
    QFile record(file_);
    if (!file_.isEmpty() && record.open(QIODevice::ReadOnly)) {
        const auto value = record.read(16);
        if (value == "low")
            delivered_ = Level::Low;
        else if (value == "critical")
            delivered_ = Level::Critical;
    }
    connect(&device_, &DisplayBattery::batteryChanged, this, &BatteryWarnings::evaluate);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        owner_ = owner;
        if (!owner.isEmpty() && !pending_) {
            attempted_ = Level::None;
            retryDelayMs_ = 2000;
            evaluate();
        }
    });
    if (notifications_.interface())
        owner_ = notifications_.interface()->serviceOwner(notificationsName).value();
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, [this] {
        attempted_ = Level::None;
        evaluate();
    });
}

void BatteryWarnings::setEnabled(bool enabled)
{
    enabled_ = enabled;
    retry_.stop();
    retryDelayMs_ = 2000;
    attempted_ = Level::None;
    // Keep observing an already warned discharge until recharge, even during an opt-out.
    device_.setActive(enabled || delivered_ != Level::None || pending_);
    evaluate();
}

void BatteryWarnings::setDelivered(Level level)
{
    if (delivered_ == level)
        return;
    delivered_ = level;
    if (file_.isEmpty())
        return;
    if (level == Level::None) {
        QFile::remove(file_);
        return;
    }
    if (!QDir().mkpath(QFileInfo(file_).absolutePath()))
        return;
    QSaveFile record(file_);
    const QByteArray value = level == Level::Low ? "low" : "critical";
    if (record.open(QIODevice::WriteOnly) && record.write(value) == value.size())
        record.commit();
}

void BatteryWarnings::evaluate()
{
    const auto sample = device_.battery();
    if (sample.isEmpty())
        return;
    const auto state = sample.value("state").toString();
    if (state == "charging" || state == "fully-charged" || state == "pending-charge") {
        if (!charging_)
            ++cycle_;
        charging_ = true;
        retry_.stop();
        retryDelayMs_ = 2000;
        attempted_ = Level::None;
        setDelivered(Level::None);
        if (!enabled_ && !pending_)
            device_.setActive(false);
        return;
    }
    if (state != "discharging" && state != "empty" && state != "pending-discharge")
        return;
    charging_ = false;
    const uint level = sample.value("warningLevel").toUInt();
    const auto warning = level == 3 ? Level::Low : (level == 4 || level == 5) ? Level::Critical : Level::None;
    if (enabled_ && !pending_ && warning > delivered_ && warning > attempted_)
        send(warning, sample.value("kind") == QStringLiteral("ups"));
}

void BatteryWarnings::send(Level level, bool ups)
{
    retry_.stop();
    pending_ = true;
    attempted_ = level;
    const bool critical = level == Level::Critical;
    const auto title = ups ? (critical ? tr("Critically low UPS battery") : tr("Low UPS battery"))
                           : (critical ? tr("Critically low battery") : tr("Low battery"));
    const auto body = critical ? tr("Save your work and connect to power.") : tr("Connect to power to recharge.");
    const QVariantMap hints{{"urgency", QVariant::fromValue(quint8(critical ? 2 : 1))},
                            {"category", QStringLiteral("device")}};
    const auto destination = owner_.isEmpty() ? notificationsName : owner_;
    auto request = QDBusMessage::createMethodCall(destination, QStringLiteral("/org/freedesktop/Notifications"),
                                                   notificationsName, QStringLiteral("Notify"));
    request << tr("Power") << quint32(0) << QStringLiteral("battery-caution") << title << body
            << QStringList{} << hints << -1;
    const auto cycle = cycle_;
    auto *call = new QDBusPendingCallWatcher(notifications_.asyncCall(request, 5000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, cycle, level, owner = owner_] {
        const QDBusPendingReply<quint32> reply = *call;
        call->deleteLater();
        pending_ = false;
        if (cycle_ == cycle) {
            if (!reply.isError() && reply.value() != 0) {
                setDelivered(level);
                retryDelayMs_ = 2000;
            } else if (enabled_ && !owner_.isEmpty() && owner_ != owner
                       && (!owner.isEmpty() || reply.error().type() == QDBusError::ServiceUnknown)) {
                // A failed request to the departing provider did not reach its replacement.
                attempted_ = Level::None;
            } else if (enabled_ && (reply.error().type() == QDBusError::LimitsExceeded
                                    || reply.error().type() == QDBusError::NoMemory)) {
                // The server definitively refused the notification. Back off while its queue is full.
                retry_.start(retryDelayMs_);
                retryDelayMs_ = qMin(60000, retryDelayMs_ * 4);
            }
        }
        if (!enabled_ && delivered_ == Level::None)
            device_.setActive(false);
        evaluate();
    });
}

} // namespace HyprShelld
