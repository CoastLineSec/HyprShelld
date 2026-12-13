#include "charge_limits.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QTimer>

#include <algorithm>
#include <cmath>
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
const QMap<QString, QString> healthFields{{"EnergyFull", "fullWh"}, {"EnergyFullDesign", "designWh"},
                                          {"ChargeCycles", "cycles"}};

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

QVariantMap batteryIdentity(const QString &path, const QVariantMap &values)
{
    const auto type = values.value("Type");
    if (type.metaType().id() != QMetaType::UInt || type.toUInt() != 2
        || !typedBool(values.value("IsPresent")) || !typedBool(values.value("PowerSupply")))
        return {};

    auto slot = path.section(u'/', -1);
    if (slot.startsWith("battery_") && slot.size() > 8)
        slot.remove(0, 8);
    const auto model = values.value("Model").toString().simplified();
    return {{"path", path}, {"label", model.isEmpty() ? ChargeLimits::tr("Battery %1").arg(slot)
                                                      : ChargeLimits::tr("%1 (%2)").arg(model, slot)}};
}

QVariantMap chargeRow(QVariantMap identity, const QVariantMap &values)
{
    const auto enabled = values.value("ChargeThresholdEnabled");
    if (identity.isEmpty() || !typedBool(values.value("ChargeThresholdSupported"))
        || enabled.metaType().id() != QMetaType::Bool)
        return {};
    const auto mask = values.value("ChargeThresholdSettingsSupported");
    identity.insert("enabled", enabled);
    identity.insert("startThreshold", threshold(values.value("ChargeStartThreshold"), mask, 1));
    identity.insert("endThreshold", threshold(values.value("ChargeEndThreshold"), mask, 2));
    return identity;
}

QVariantMap healthRow(QVariantMap identity, const QVariantMap &values)
{
    if (identity.isEmpty())
        return {};
    for (auto field = healthFields.cbegin(); field != healthFields.cend(); ++field) {
        const auto value = values.value(field.key());
        if (field.key() == "ChargeCycles") {
            if (value.metaType().id() == QMetaType::Int && value.toInt() >= 0)
                identity.insert(field.value(), value);
        } else if (value.metaType().id() == QMetaType::Double && std::isfinite(value.toDouble())
                   && value.toDouble() > 0) {
            identity.insert(field.value(), value);
        }
    }
    return identity;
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
    emit batteryHealthChanged();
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
    if (devices_.remove(path.path())) {
        emit changed();
        emit batteryHealthChanged();
    }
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
    const auto modified = [&](const QString &field) { return changedValues.contains(field) || invalidated.contains(field); };
    bool healthModified = false;
    bool healthInvalidated = false;
    auto &health = devices_[message.path()].health;
    for (auto field = healthFields.cbegin(); field != healthFields.cend(); ++field) {
        if (modified(field.key()))
            healthModified = true;
        if (invalidated.contains(field.key()) && health.remove(field.value()))
            healthInvalidated = true;
    }
    if (std::any_of(fields.cbegin(), fields.cend(), modified))
        read(message.path());
    else if (healthModified)
        read(message.path(), ReadScope::Health);
    if (healthInvalidated)
        emit batteryHealthChanged();
}

void ChargeLimits::read(const QString &path, ReadScope scope)
{
    auto &entry = devices_[path];
    const bool wasWritable = scope == ReadScope::All && !entry.read && !entry.row.isEmpty() && !entry.write;
    const auto token = entry.healthRead = ++sequence_;
    if (scope == ReadScope::All)
        entry.read = token;
    auto call = QDBusMessage::createMethodCall(owner_, path, properties, "GetAll");
    call << deviceInterface;
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, path, token, scope] {
        watch->deleteLater();
        auto device = devices_.find(path);
        if (device == devices_.end() || (device->read != token && device->healthRead != token))
            return;
        const QDBusPendingReply<QVariantMap> reply = *watch;
        const auto values = reply.isError() ? QVariantMap{} : reply.value();
        const auto identity = batteryIdentity(path, values);
        bool healthChanged = false;
        if (device->healthRead == token) {
            const auto row = healthRow(identity, values);
            healthChanged = device->health != row;
            device->health = row;
        }
        if (reply.isError() && temporaryReadError(reply.error())) {
            QTimer::singleShot(1500, this, [this, path, token, scope] {
                const auto d = devices_.constFind(path);
                if (d != devices_.cend() && (scope == ReadScope::All ? d->read : d->healthRead) == token)
                    read(path, scope);
            });
        }
        if (device->read == token) {
            device->readFailed = reply.isError();
            if (!reply.isError()) {
                device->read = 0;
                device->row = chargeRow(identity, values);
                if (device->confirming && !device->row.isEmpty() && device->row.value("enabled") != device->requested)
                    device->error = tr("The battery reported a different charge limit setting.");
            }
            if (device->confirming) {
                device->confirming = false;
                device->write = 0;
            }
            emit changed();
        }
        if (healthChanged)
            emit batteryHealthChanged();
    });
    if (wasWritable)
        emit changed();
}

QVariantList ChargeLimits::batteryHealth() const
{
    QVariantList result;
    for (const auto &device : devices_) {
        if (!device.health.isEmpty())
            result.append(device.health);
    }
    return result;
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
