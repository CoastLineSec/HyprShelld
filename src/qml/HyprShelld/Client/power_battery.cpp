#include "power_battery.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#include <cmath>
#include <limits>
#include <utility>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.freedesktop.UPower");
const QString path = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
const QString device = QStringLiteral("org.freedesktop.UPower.Device");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString updates = QStringLiteral("PropertiesChanged");
const auto updateSlot = SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage));
const QStringList fields{"IsPresent", "Type", "State", "Percentage", "TimeToFull", "TimeToEmpty"};

QVariantMap batterySnapshot(const QVariantMap &values)
{
    const auto present = values.value("IsPresent");
    const auto type = values.value("Type");
    if (present.metaType().id() != QMetaType::Bool || !present.toBool()
        || type.metaType().id() != QMetaType::UInt || (type.toUInt() != 2 && type.toUInt() != 3))
        return {};

    const auto charge = values.value("Percentage");
    const double level = charge.toDouble();
    const bool knownLevel = charge.metaType().id() == QMetaType::Double && std::isfinite(level)
        && level >= 0 && level <= 100;
    const QStringList states{"unknown", "charging", "discharging", "empty", "fully-charged", "pending-charge", "pending-discharge"};
    const auto reportedState = values.value("State");
    const uint state = reportedState.metaType().id() == QMetaType::UInt ? reportedState.toUInt() : 0;
    QVariant estimate;
    if (state == 1)
        estimate = values.value("TimeToFull");
    else if (state == 2)
        estimate = values.value("TimeToEmpty");
    const qint64 seconds = estimate.toLongLong();
    const bool knownTime = estimate.metaType().id() == QMetaType::LongLong && seconds > 0
        && seconds <= std::numeric_limits<int>::max();
    return {{"kind", type.toUInt() == 2 ? QStringLiteral("battery") : QStringLiteral("ups")},
            {"percentage", knownLevel ? level : -1.0},
            {"state", state < states.size() ? states.at(state) : states.first()},
            {"secondsRemaining", knownTime ? int(seconds) : 0}};
}
}

PowerBattery::PowerBattery(QObject *parent) : PowerBattery(QDBusConnection::systemBus(), parent) {}

PowerBattery::PowerBattery(QDBusConnection system, QObject *parent) : QObject(parent), bus_(std::move(system))
{
    watcher_.setConnection(bus_);
    watcher_.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        if (!active_)
            return;
        reset(owner);
        if (!owner.isEmpty())
            refresh();
    });
    retry_.setSingleShot(true);
    retry_.setInterval(3000);
    connect(&retry_, &QTimer::timeout, this, &PowerBattery::refresh);
}

void PowerBattery::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    reset({});
    if (active) {
        watcher_.addWatchedService(service);
        bus_.connect(service, path, properties, updates, {device}, QStringLiteral("sa{sv}as"), this, updateSlot);
        // The first read may activate an installed but idle UPower daemon.
        refresh();
    } else {
        watcher_.removeWatchedService(service);
        bus_.disconnect(service, path, properties, updates, {device}, QStringLiteral("sa{sv}as"), this, updateSlot);
    }
    emit activeChanged();
}

void PowerBattery::reset(const QString &owner)
{
    ++generation_;
    owner_ = owner;
    retry_.stop();
    reading_ = false;
    refreshPending_ = false;
    haveSnapshot_ = false;
    values_.clear();
    publish();
}

void PowerBattery::refresh()
{
    if (!active_)
        return;
    if (reading_) {
        refreshPending_ = true;
        return;
    }
    retry_.stop();
    reading_ = true;
    const auto generation = generation_;
    auto call = QDBusMessage::createMethodCall(owner_.isEmpty() ? service : owner_, path, properties, "GetAll");
    call << device;
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, generation] {
        watch->deleteLater();
        if (generation != generation_)
            return;
        reading_ = false;
        if (std::exchange(refreshPending_, false)) {
            refresh();
            return;
        }
        const QDBusPendingReply<QVariantMap> reply = *watch;
        if (reply.isError()) {
            haveSnapshot_ = false;
            values_.clear();
            publish();
            // Startup can expose the service name before its display device.
            const auto error = reply.error().type();
            if (error == QDBusError::UnknownObject || error == QDBusError::UnknownInterface
                || error == QDBusError::NoReply || error == QDBusError::Timeout || error == QDBusError::TimedOut)
                retry_.start();
            return;
        }
        owner_ = watch->reply().service();
        haveSnapshot_ = true;
        values_.clear();
        const auto all = reply.value();
        for (const auto &field : fields) {
            if (all.contains(field))
                values_.insert(field, all.value(field));
        }
        publish();
    });
}

void PowerBattery::propertiesChanged(const QString &interface, const QVariantMap &changed,
                                     const QStringList &invalidated, const QDBusMessage &message)
{
    if (!active_ || interface != device || (!owner_.isEmpty() && message.service() != owner_))
        return;
    bool relevant = false;
    bool invalid = false;
    for (const auto &field : fields) {
        if (changed.contains(field)) {
            relevant = true;
            values_.insert(field, changed.value(field));
        }
        if (invalidated.contains(field)) {
            invalid = true;
            values_.remove(field);
        }
    }
    if (!relevant && !invalid)
        return;
    if (haveSnapshot_)
        publish();
    // Any late GetAll reply predating this event must not overwrite the update.
    if (reading_ || !haveSnapshot_ || invalid)
        refresh();
}

void PowerBattery::publish()
{
    const auto next = batterySnapshot(values_);
    if (next == battery_)
        return;
    battery_ = next;
    emit batteryChanged();
}

} // namespace HyprShelld
