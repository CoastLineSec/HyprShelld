#include "charge_limits.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QTimer>

#include <utility>

namespace HyprShelld {
namespace {
const QString upower = QStringLiteral("org.freedesktop.UPower");
const QString root = QStringLiteral("/org/freedesktop/UPower");
const QString deviceInterface = QStringLiteral("org.freedesktop.UPower.Device");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QStringList fields{"Type", "PowerSupply", "IsPresent", "Model", "ChargeThresholdSupported",
                         "ChargeThresholdEnabled", "ChargeStartThreshold", "ChargeEndThreshold",
                         "ChargeThresholdSettingsSupported"};

bool typedBool(const QVariant &value)
{
    return value.metaType().id() == QMetaType::Bool && value.toBool();
}

int threshold(const QVariant &value, const QVariant &mask, uint bit)
{
    if (mask.isValid() && (mask.metaType().id() != QMetaType::UInt || !(mask.toUInt() & bit)))
        return -1;
    return value.metaType().id() == QMetaType::UInt && value.toUInt() <= 100 ? value.toInt() : -1;
}

QVariantMap batteryRow(const QString &path, const QVariantMap &values)
{
    const auto type = values.value("Type");
    const auto enabled = values.value("ChargeThresholdEnabled");
    if (type.metaType().id() != QMetaType::UInt || type.toUInt() != 2
        || !typedBool(values.value("IsPresent")) || !typedBool(values.value("PowerSupply"))
        || !typedBool(values.value("ChargeThresholdSupported")) || enabled.metaType().id() != QMetaType::Bool)
        return {};

    auto slot = path.section(u'/', -1);
    if (slot.startsWith("battery_") && slot.size() > 8)
        slot.remove(0, 8);
    const auto model = values.value("Model").toString().simplified();
    const auto mask = values.value("ChargeThresholdSettingsSupported");
    return {{"path", path}, {"enabled", enabled},
            {"label", model.isEmpty() ? ChargeLimits::tr("Battery %1").arg(slot)
                                      : ChargeLimits::tr("%1 (%2)").arg(model, slot)},
            {"startThreshold", threshold(values.value("ChargeStartThreshold"), mask, 1)},
            {"endThreshold", threshold(values.value("ChargeEndThreshold"), mask, 2)}};
}

bool temporaryReadError(const QDBusError &error)
{
    return error.type() == QDBusError::UnknownObject || error.type() == QDBusError::UnknownMethod
        || error.type() == QDBusError::UnknownInterface || error.type() == QDBusError::NoReply
        || error.type() == QDBusError::Timeout || error.type() == QDBusError::TimedOut;
}
}

ChargeLimits::ChargeLimits(QObject *parent) : ChargeLimits(QDBusConnection::systemBus(), parent) {}

ChargeLimits::ChargeLimits(QDBusConnection system, QObject *parent) : QObject(parent), bus_(std::move(system))
{
    watcher_.setConnection(bus_);
    watcher_.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        if (active_ && owner_ != owner)
            useOwner(owner);
    });
}

void ChargeLimits::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    const auto added = SLOT(deviceAdded(QDBusObjectPath,QDBusMessage));
    const auto removed = SLOT(deviceRemoved(QDBusObjectPath,QDBusMessage));
    const auto updated = SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage));
    if (active_) {
        watcher_.addWatchedService(upower);
        bus_.connect(upower, root, upower, "DeviceAdded", this, added);
        bus_.connect(upower, root, upower, "DeviceRemoved", this, removed);
        bus_.connect(upower, {}, properties, "PropertiesChanged", {deviceInterface}, "sa{sv}as", this, updated);
        useOwner(bus_.interface() ? bus_.interface()->serviceOwner(upower).value() : QString());
        if (owner_.isEmpty()) {
            auto call = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                       "org.freedesktop.DBus", "StartServiceByName");
            call << upower << uint(0);
            bus_.asyncCall(call);
        }
    } else {
        watcher_.removeWatchedService(upower);
        bus_.disconnect(upower, root, upower, "DeviceAdded", this, added);
        bus_.disconnect(upower, root, upower, "DeviceRemoved", this, removed);
        bus_.disconnect(upower, {}, properties, "PropertiesChanged", {deviceInterface}, "sa{sv}as", this, updated);
        useOwner({});
    }
    emit activeChanged();
}

void ChargeLimits::useOwner(const QString &owner)
{
    owner_ = owner;
    enumeration_ = 0;
    removedWhileEnumerating_.clear();
    devices_.clear();
    emit changed();
    if (!owner.isEmpty())
        enumerate();
}

void ChargeLimits::enumerate()
{
    const auto token = enumeration_ = ++sequence_;
    const auto call = QDBusMessage::createMethodCall(owner_, root, upower, "EnumerateDevices");
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, token] {
        watch->deleteLater();
        if (enumeration_ != token)
            return;
        const QDBusPendingReply<QList<QDBusObjectPath>> reply = *watch;
        if (reply.isError() && temporaryReadError(reply.error())) {
            QTimer::singleShot(1500, this, [this, token] {
                if (enumeration_ == token)
                    enumerate();
            });
            return;
        }
        if (!reply.isError()) {
            for (const auto &path : reply.value()) {
                if (!removedWhileEnumerating_.contains(path.path()))
                    add(path.path());
            }
        }
        enumeration_ = 0;
        removedWhileEnumerating_.clear();
    });
}

void ChargeLimits::deviceAdded(const QDBusObjectPath &path, const QDBusMessage &message)
{
    if (owner_.isEmpty() || message.service() != owner_)
        return;
    removedWhileEnumerating_.remove(path.path());
    add(path.path());
}

void ChargeLimits::deviceRemoved(const QDBusObjectPath &path, const QDBusMessage &message)
{
    if (owner_.isEmpty() || message.service() != owner_)
        return;
    if (enumeration_)
        removedWhileEnumerating_.insert(path.path());
    if (devices_.remove(path.path()))
        emit changed();
}

void ChargeLimits::add(const QString &path)
{
    if (devices_.contains(path) || !path.startsWith("/org/freedesktop/UPower/devices/")
        || path == QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"))
        return;
    devices_.insert(path, Device{});
    read(path);
}

void ChargeLimits::propertiesChanged(const QString &interface, const QVariantMap &changedValues,
                                    const QStringList &invalidated, const QDBusMessage &message)
{
    if (owner_.isEmpty() || message.service() != owner_ || interface != deviceInterface
        || !devices_.contains(message.path()))
        return;
    for (const auto &field : fields) {
        if (changedValues.contains(field) || invalidated.contains(field)) {
            read(message.path());
            return;
        }
    }
}

void ChargeLimits::read(const QString &path)
{
    auto &entry = devices_[path];
    const bool wasWritable = !entry.read && !entry.row.isEmpty() && !entry.write;
    const auto token = entry.read = ++sequence_;
    auto call = QDBusMessage::createMethodCall(owner_, path, properties, "GetAll");
    call << deviceInterface;
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, path, token] {
        watch->deleteLater();
        auto device = devices_.find(path);
        if (device == devices_.end() || device->read != token)
            return;
        const QDBusPendingReply<QVariantMap> reply = *watch;
        device->readFailed = reply.isError();
        if (reply.isError()) {
            if (temporaryReadError(reply.error())) {
                QTimer::singleShot(1500, this, [this, path, token] {
                    const auto d = devices_.constFind(path);
                    if (d != devices_.cend() && d->read == token)
                        read(path);
                });
            }
        } else {
            device->read = 0;
            device->row = batteryRow(path, reply.value());
            if (device->confirming && !device->row.isEmpty() && device->row.value("enabled") != device->requested)
                device->error = tr("The battery reported a different charge limit setting.");
        }
        if (device->confirming) {
            device->confirming = false;
            device->write = 0;
        }
        emit changed();
    });
    if (wasWritable)
        emit changed();
}

QVariantList ChargeLimits::batteries() const
{
    QVariantList result;
    for (const auto &device : devices_) {
        if (device.row.isEmpty())
            continue;
        auto row = device.row;
        row.insert("busy", device.write != 0);
        row.insert("writable", device.read == 0);
        row.insert("errorText", device.readFailed ? tr("Could not confirm the current battery charge limit.") : device.error);
        result.append(row);
    }
    return result;
}

void ChargeLimits::setEnabled(const QString &path, bool enabled)
{
    auto device = devices_.find(path);
    if (device == devices_.end() || device->row.isEmpty() || device->read || device->write
        || device->row.value("enabled") == enabled)
        return;
    const auto token = device->write = ++sequence_;
    device->error.clear();
    device->requested = enabled;
    auto call = QDBusMessage::createMethodCall(owner_, path, deviceInterface, "EnableChargeThreshold");
    call.setInteractiveAuthorizationAllowed(true);
    call << enabled;
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 120000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, path, token] {
        watch->deleteLater();
        auto device = devices_.find(path);
        if (device == devices_.end() || device->write != token)
            return;
        const QDBusPendingReply<> reply = *watch;
        if (reply.isError()) {
            device->write = 0;
            const auto error = reply.error();
            if (error.type() == QDBusError::AccessDenied || error.name().endsWith("NotAuthorized")
                || error.name().endsWith("InteractiveAuthorizationRequired"))
                device->error = tr("Permission to change the battery charge limit was denied.");
            else
                device->error = tr("Could not change the battery charge limit.");
        } else {
            device->confirming = true;
        }
        // Read back even if the method emitted no change, or authorization was refused.
        read(path);
        emit changed();
    });
    emit changed();
}

} // namespace HyprShelld
