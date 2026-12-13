#include "bluetooth_client.h"
#include "bluetooth_agent.h"
#include "config/bluetooth_adapter.h"

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusPendingReply>

#include <algorithm>
#include <utility>

namespace HyprShelld {
namespace {
const QString bluez = QStringLiteral("org.bluez");
const QString adapter = QStringLiteral("org.bluez.Adapter1");
const QString device = QStringLiteral("org.bluez.Device1");
const QString battery = QStringLiteral("org.bluez.Battery1");
const QString manager = QStringLiteral("org.freedesktop.DBus.ObjectManager");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString root = QStringLiteral("/");
const QStringList fields{"Address", "Alias", "Name", "Powered", "PowerState", "Discoverable", "DiscoverableTimeout"};
const QStringList deviceFields{"Adapter", "Address", "Alias", "Name", "Paired", "Connected", "Blocked", "Trusted",
                               "Icon", "Class", "Appearance", "UUIDs"};
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

QVariantMap identity(const QVariantMap &values)
{
    const auto address = values.value("Address").toString().toUpper();
    if (!isBluetoothAdapterAddress(address))
        return {};
    QString name = values.value("Alias").toString().trimmed();
    if (name.isEmpty()) name = values.value("Name").toString().trimmed();
    return {{"address", address}, {"name", name.isEmpty() ? address : name}};
}

QVariantMap rowFor(const QVariantMap &values)
{
    auto row = identity(values);
    if (row.isEmpty()) return {};
    const auto power = values.value("Powered");
    const bool known = power.metaType() == QMetaType::fromType<bool>();
    row.insert("powered", known && power.toBool());
    row.insert("powerKnown", known);
    row.insert("blocked", values.value("PowerState").toString() == u"off-blocked");
    const auto visible = values.value("Discoverable");
    const auto timeout = values.value("DiscoverableTimeout");
    if (visible.metaType() == QMetaType::fromType<bool>()) row.insert("discoverable", visible);
    if (timeout.metaType() == QMetaType::fromType<uint>()) row.insert("discoverableTimeout", timeout);
    return row;
}

bool isPaired(const QVariantMap &values)
{
    const auto paired = values.value("Paired");
    return paired.metaType() == QMetaType::fromType<bool>() && paired.toBool();
}

bool isConnected(const QVariantMap &values)
{
    const auto connected = values.value("Connected");
    return connected.metaType() == QMetaType::fromType<bool>() && connected.toBool();
}

void setBatteryPercentage(QVariantMap &row, const QVariant &value)
{
    if (value.metaType() == QMetaType::fromType<uchar>() && value.toInt() <= 100)
        row.insert("batteryPercentage", value.toInt());
    else
        row.remove("batteryPercentage");
}

QString inputKind(const QVariantMap &values)
{
    // Bluetooth Classic uses the peripheral class bits. LE uses GAP appearance.
    const auto icon = values.value("Icon").toString();
    const auto deviceClass = values.value("Class").toUInt();
    const auto peripheral = (deviceClass & 0x1f00) == 0x0500;
    const auto appearance = values.value("Appearance").toUInt();
    const bool keyboard = icon == u"input-keyboard" || (peripheral && (deviceClass & 0x40)) || appearance == 0x03c1;
    const bool mouse = icon == u"input-mouse" || (peripheral && (deviceClass & 0x80)) || appearance == 0x03c2;
    if (keyboard && mouse) return QStringLiteral("input");
    if (keyboard) return QStringLiteral("keyboard");
    if (mouse) return QStringLiteral("mouse");

    const auto services = values.value("UUIDs").toStringList();
    if (peripheral || (appearance >> 6) == 0x0f || icon.startsWith(u"input-")
        || services.contains(QStringLiteral("00001124-0000-1000-8000-00805f9b34fb"), Qt::CaseInsensitive)
        || services.contains(QStringLiteral("00001812-0000-1000-8000-00805f9b34fb"), Qt::CaseInsensitive))
        return QStringLiteral("input");
    if (icon.isEmpty() && !deviceClass && !appearance && services.isEmpty()) return QStringLiteral("unknown");
    return {};
}

QVariantMap pairedRow(const QVariantMap &values, const QVariant &percentage)
{
    auto row = identity(values);
    if (row.isEmpty()) return {};
    const auto connected = values.value("Connected");
    const bool known = connected.metaType() == QMetaType::fromType<bool>();
    row.insert("connected", known && connected.toBool());
    row.insert("connectionKnown", known);
    row.insert("inputKind", inputKind(values));
    const auto blocked = values.value("Blocked");
    if (blocked.metaType() == QMetaType::fromType<bool>()) row.insert("blocked", blocked);
    const auto trusted = values.value("Trusted");
    if (trusted.metaType() == QMetaType::fromType<bool>()) row.insert("trusted", trusted);
    setBatteryPercentage(row, percentage);
    return row;
}

QString uniquePath(const QMap<QString, QVariantMap> &rows, const QString &address)
{
    QString path;
    for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
        if (it->value("address") != address) continue;
        if (!path.isEmpty()) return {};
        path = it.key();
    }
    return path;
}

QVariantList sortedDevices(const QMap<QString, QVariantMap> &devices)
{
    QVariantList rows;
    for (const auto &row : devices) rows.append(row);
    std::sort(rows.begin(), rows.end(), [](const QVariant &left, const QVariant &right) {
        const auto a = left.toMap(), b = right.toMap();
        const auto order = QString::compare(a.value("name").toString(), b.value("name").toString(), Qt::CaseInsensitive);
        return order == 0 ? a.value("address").toString() < b.value("address").toString() : order < 0;
    });
    return rows;
}
}

BluetoothClient::BluetoothClient(QObject *parent) : BluetoothClient(QDBusConnection::systemBus(), parent) {}

BluetoothClient::BluetoothClient(QDBusConnection bus, QObject *parent) : QObject(parent), bus_(std::move(bus))
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    watcher_.setConnection(bus_);
    watcher_.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        if (active_) useOwner(owner);
    });
    retry_.setSingleShot(true);
    retry_.setInterval(3000);
    connect(&retry_, &QTimer::timeout, this, &BluetoothClient::refresh);
    // ObjectManager updates can arrive just after the method reply.
    deviceConfirmation_.setSingleShot(true);
    deviceConfirmation_.setInterval(2000);
    connect(&deviceConfirmation_, &QTimer::timeout, this, &BluetoothClient::refresh);
    nameConfirmation_.setSingleShot(true);
    nameConfirmation_.setInterval(2000);
    connect(&nameConfirmation_, &QTimer::timeout, this, &BluetoothClient::refresh);
    countdown_.setSingleShot(true);
    countdown_.setTimerType(Qt::PreciseTimer);
    connect(&countdown_, &QTimer::timeout, this, [this] {
        updateCountdown();
        if (remainingSeconds_ == 0) refresh();
    });
    connect(this, &BluetoothClient::changed, this, &BluetoothClient::updateCountdown);
    initializeDiscovery();
}

BluetoothClient::~BluetoothClient()
{
    resetDiscovery();
}

void BluetoothClient::setActive(bool active)
{
    if (active == active_) return;
    active_ = active;
    const auto watchSignal = [this, active](const QString &path, const QString &interface, const QString &member,
                                            const QStringList &arguments, const QString &signature, const char *slot) {
        if (active) bus_.connect(bluez, path, interface, member, arguments, signature, this, slot);
        else bus_.disconnect(bluez, path, interface, member, arguments, signature, this, slot);
    };
    watchSignal(root, manager, "InterfacesAdded", {}, "oa{sa{sv}}", SLOT(interfacesChanged(QDBusMessage)));
    watchSignal(root, manager, "InterfacesRemoved", {}, "oas", SLOT(interfacesChanged(QDBusMessage)));
    watchSignal({}, properties, "PropertiesChanged", {adapter}, "sa{sv}as",
                SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)));
    if (!deviceAdapter_.isEmpty() || !readoutAdapter_.isEmpty()) watchDeviceChanges(active);
    if (active) {
        watcher_.addWatchedService(bluez);
        lookingUp_ = true;
        auto message = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                       "org.freedesktop.DBus", "GetNameOwner");
        message << bluez;
        auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(message, 3000), this);
        connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, generation = generation_] {
            watch->deleteLater();
            if (generation != generation_) return;
            QDBusPendingReply<QString> reply = *watch;
            useOwner(reply.isError() ? QString{} : reply.value());
        });
        emit changed();
    } else {
        watcher_.removeWatchedService(bluez);
        useOwner({});
    }
    emit activeChanged();
}

void BluetoothClient::watchDeviceChanges(bool watch)
{
    const auto slot = SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage));
    for (const auto &interface : {device, battery}) {
        if (watch)
            bus_.connect(bluez, {}, properties, "PropertiesChanged", {interface}, "sa{sv}as", this, slot);
        else
            bus_.disconnect(bluez, {}, properties, "PropertiesChanged", {interface}, "sa{sv}as", this, slot);
    }
}

void BluetoothClient::updateBattery(const QString &path, const QVariant &percentage)
{
    if (deviceAdapter_.isEmpty() && readoutAdapter_.isEmpty()) return;
    // Do not let an older inventory replace a battery update or miss a
    // Battery1 interface added while its Device1 is still being loaded.
    if (reading_) refreshPending_ = true;
    bool updated = false;
    for (auto *rows : {&devicesByPath_, &connectedByPath_}) {
        const auto row = rows->find(path);
        if (row == rows->end()) continue;
        const auto previous = row->value("batteryPercentage");
        setBatteryPercentage(row.value(), percentage);
        if (row->value("batteryPercentage") != previous) updated = true;
    }
    if (updated) emit changed();
}

// Keep passive status independent of the panel's pairing and management lifetime.
void BluetoothClient::setReadoutAdapter(const QString &address)
{
    const auto selection = isBluetoothAdapterAddress(address) ? address : QString{};
    if (selection == readoutAdapter_) return;
    if (active_ && deviceAdapter_.isEmpty() && readoutAdapter_.isEmpty() != selection.isEmpty())
        watchDeviceChanges(!selection.isEmpty());
    readoutAdapter_ = selection;
    connectedByPath_.clear();
    if (available() && !selection.isEmpty()) refresh();
    else emit changed();
    emit readoutAdapterChanged();
}

void BluetoothClient::setDeviceAdapter(const QString &address)
{
    const auto selection = isBluetoothAdapterAddress(address) ? address : QString{};
    if (selection == deviceAdapter_) return;
    if (adapterAction_ == AdapterAction::Timeout) finishRequest({});
    if (active_ && readoutAdapter_.isEmpty() && deviceAdapter_.isEmpty() != selection.isEmpty())
        watchDeviceChanges(!selection.isEmpty());
    resetDiscovery();
    deviceAdapter_ = selection;
    devicesByPath_.clear();
    finishDeviceRequest({});
    if (available() && !deviceAdapter_.isEmpty()) refresh();
    else emit changed();
    emit deviceAdapterChanged();
}

void BluetoothClient::useOwner(const QString &owner)
{
    resetDiscovery();
    ++generation_;
    const bool interrupted = busy();
    inventoryFailed_ = false;
    owner_ = owner;
    lookingUp_ = reading_ = refreshPending_ = false;
    retry_.stop();
    byPath_.clear();
    visibilityDeadlines_.clear();
    connectedByPath_.clear();
    devicesByPath_.clear();
    if (active_ && !pendingDevicePath_.isEmpty())
        finishDeviceRequest(tr("Bluetooth restarted before the device change was confirmed."));
    else if (!active_ || owner_.isEmpty())
        finishDeviceRequest({});
    if (active_ && interrupted)
        finishRequest(tr("Bluetooth restarted before the adapter change was confirmed."));
    else if (!active_ || owner_.isEmpty())
        finishRequest({});
    if (available()) refresh();
    else emit changed();
}

void BluetoothClient::refresh()
{
    if (!available()) return;
    if (reading_) {
        refreshPending_ = true;
        return;
    }
    retry_.stop();
    reading_ = true;
    auto message = QDBusMessage::createMethodCall(owner_, root, manager, "GetManagedObjects");
    message.setAutoStartService(false);
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(message, 5000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, generation = generation_] {
        watch->deleteLater();
        if (generation != generation_) return;
        reading_ = false;
        // Signals and completed writes may overlap an older ObjectManager reply.
        if (std::exchange(refreshPending_, false)) {
            refresh();
            return;
        }
        const QDBusPendingReply<Objects> reply = *watch;
        const auto previous = std::exchange(byPath_, {});
        connectedByPath_.clear();
        devicesByPath_.clear();
        inventoryFailed_ = reply.isError();
        if (inventoryFailed_) {
            resetDiscovery();
            if (!pendingDevicePath_.isEmpty()) finishDeviceRequest(tr("Could not confirm the device change."));
            if (busy()) finishRequest(tr("Could not confirm the Bluetooth adapter change."));
            const auto reason = reply.error().type();
            if (reason == QDBusError::UnknownObject || reason == QDBusError::UnknownMethod
                || reason == QDBusError::NoReply || reason == QDBusError::Timeout || reason == QDBusError::TimedOut)
                retry_.start();
        } else {
            const auto objects = reply.value();
            for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
                const auto entry = it->constFind(adapter);
                if (entry == it->cend()) continue;
                const auto row = rowFor(entry.value());
                if (row.isEmpty()) continue;
                const auto path = it.key().path();
                byPath_.insert(path, row);
                trackVisibility(path, previous.value(path), row);
            }
            if (!deviceAdapter_.isEmpty() || !readoutAdapter_.isEmpty()) {
                const auto selectedPath = pathFor(deviceAdapter_);
                const auto readoutPath = pathFor(readoutAdapter_);
                const bool showConnections = byPath_.value(readoutPath).value("powered").toBool();
                QMap<QString, QVariantMap> nearby;
                if (!selectedPath.isEmpty() || showConnections) {
                    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
                        const auto entry = it->constFind(device);
                        if (entry == it->cend()) continue;
                        const auto path = it.key().path();
                        const auto &values = entry.value();
                        const auto ownerPath = values.value("Adapter").value<QDBusObjectPath>().path();
                        if (showConnections && ownerPath == readoutPath && isConnected(values)) {
                            auto row = identity(values);
                            if (!row.isEmpty()) {
                                setBatteryPercentage(row, it->value(battery).value("Percentage"));
                                connectedByPath_.insert(path, row);
                            }
                        }
                        if (selectedPath.isEmpty() || ownerPath != selectedPath) continue;
                        if (isPaired(values)) {
                            const auto row = pairedRow(values, it->value(battery).value("Percentage"));
                            if (!row.isEmpty()) devicesByPath_.insert(path, row);
                            continue;
                        }
                        if (!discoveryOpen() || values.value("Blocked").toBool()
                            || values.value("Paired").metaType() != QMetaType::fromType<bool>()) continue;
                        // BlueZ retains unpaired objects after discovery. Only
                        // show live findings, then keep them through scan stop.
                        const bool detected = scanning() && !startingScan_
                            && (seenDuringScan_.contains(path) || values.contains("RSSI"));
                        if (!detected && !nearbyByPath_.contains(path)) continue;
                        const auto row = identity(values);
                        if (!row.isEmpty()) nearby.insert(path, row);
                    }
                }
                nearbyByPath_ = std::move(nearby);
                if (discoveryOpen()) checkDiscovery();
                checkDeviceRequest();
            }
            if (busy()) checkAdapterRequest();
        }
        emit changed();
    });
    emit changed();
}

void BluetoothClient::interfacesChanged(const QDBusMessage &message)
{
    if (message.service() != owner_) return;
    const auto args = message.arguments();
    const auto path = args.first().value<QDBusObjectPath>().path();
    if (message.member() == u"InterfacesRemoved") {
        const auto removed = args[1].toStringList();
        if (removed.contains(adapter)) {
            if (path == pathFor(readoutAdapter_)) connectedByPath_.clear();
            if (path == pathFor(deviceAdapter_)) {
                resetDiscovery();
                devicesByPath_.clear();
                if (!pendingDevicePath_.isEmpty()) finishDeviceRequest(tr("The adapter was removed."));
            }
            trackVisibility(path, byPath_.value(path), {});
            byPath_.remove(path);
            if (path == targetPath_) finishRequest(tr("The selected Bluetooth adapter was removed."));
        } else if (removed.contains(device) && (!deviceAdapter_.isEmpty() || !readoutAdapter_.isEmpty())
                   && (devicesByPath_.contains(path) || connectedByPath_.contains(path)
                       || nearbyByPath_.contains(path) || reading_ || path == pairingPath_)) {
            connectedByPath_.remove(path);
            seenDuringScan_.remove(path);
            nearbyByPath_.remove(path);
            if (path == pairingPath_) endPairing(tr("The device is no longer available."));
            devicesByPath_.remove(path);
            if (path == pendingDevicePath_ && action_ != DeviceAction::Forget)
                finishDeviceRequest(tr("The device is no longer available."));
        } else if (removed.contains(battery)) {
            updateBattery(path, {});
            return;
        } else {
            return;
        }
    } else {
        const auto added = qdbus_cast<Interfaces>(args[1]);
        if (!added.contains(adapter)) {
            if (added.contains(battery) && !added.contains(device)) {
                updateBattery(path, added.value(battery).value("Percentage"));
                return;
            }
            const auto values = added.value(device);
            const auto radio = values.value("Adapter").value<QDBusObjectPath>().path();
            const bool panel = !deviceAdapter_.isEmpty() && radio == pathFor(deviceAdapter_);
            const bool readout = !readoutAdapter_.isEmpty() && radio == pathFor(readoutAdapter_);
            if (!(panel && (isPaired(values) || scanning())) && !(readout && isConnected(values))) return;
            if (panel && scanning()) seenDuringScan_.insert(path);
        }
    }
    refresh();
}

void BluetoothClient::propertiesChanged(const QString &interface, const QVariantMap &changed,
                                       const QStringList &invalidated, const QDBusMessage &message)
{
    if (message.service() != owner_) return;
    if (interface == battery) {
        if (changed.contains("Percentage"))
            updateBattery(message.path(), changed.value("Percentage"));
        else if (invalidated.contains("Percentage") && (devicesByPath_.contains(message.path())
                 || connectedByPath_.contains(message.path()) || reading_))
            refresh();
        return;
    }
    if (interface == device) {
        if (deviceAdapter_.isEmpty() && readoutAdapter_.isEmpty()) return;
        if (scanning() && changed.contains("RSSI") && !seenDuringScan_.contains(message.path())
            && !nearbyByPath_.contains(message.path()) && !devicesByPath_.contains(message.path())
            && message.path().startsWith(discoveryPath_ + u'/')) {
            seenDuringScan_.insert(message.path());
            refresh();
            return;
        }
        const bool panel = !deviceAdapter_.isEmpty() && (devicesByPath_.contains(message.path())
            || nearbyByPath_.contains(message.path()) || scanning() || isPaired(changed) || invalidated.contains("Paired"));
        const bool readout = !readoutAdapter_.isEmpty() && (connectedByPath_.contains(message.path())
            || (isConnected(changed) && message.path().startsWith(pathFor(readoutAdapter_) + u'/')));
        if (!reading_ && !panel && !readout) return;
    }
    const auto &observed = interface == device ? deviceFields : fields;
    for (const auto &field : observed) {
        if (changed.contains(field) || invalidated.contains(field)) {
            refresh();
            return;
        }
    }
}

QVariantList BluetoothClient::adapters() const
{
    QVariantList rows;
    for (const auto &row : byPath_) rows.append(row);
    std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("address").toString() < b.toMap().value("address").toString();
    });
    return rows;
}

QString BluetoothClient::pathFor(const QString &address) const
{
    return uniquePath(byPath_, address);
}

QVariantList BluetoothClient::connectedDevices() const
{
    return sortedDevices(connectedByPath_);
}

QVariantList BluetoothClient::pairedDevices() const
{
    return sortedDevices(devicesByPath_);
}

QVariantList BluetoothClient::nearbyDevices() const
{
    return sortedDevices(nearbyByPath_);
}

bool BluetoothClient::pairDevice(const QString &adapterAddress, const QString &address)
{
    if (!discoveryOpen() || !available() || loading() || pairing_ != Pairing::Idle
        || adapterAddress != deviceAdapter_ || discoveryPath_ != pathFor(adapterAddress)) return false;
    const auto path = uniquePath(nearbyByPath_, address);
    if (path.isEmpty()) return false;
    releaseScan();
    discoveryError_.clear();
    pairingPath_ = path;
    pairingName_ = nearbyByPath_.value(path).value("name").toString();
    pairingAddress_ = address;
    pairing_ = Pairing::Registering;
    pairingTimer_.start(120000);
    agent_->start(owner_, path);
    emit changed();
    return true;
}

QString BluetoothClient::deviceAction() const
{
    switch (action_) {
    case DeviceAction::Connect: return QStringLiteral("connect");
    case DeviceAction::Disconnect: return QStringLiteral("disconnect");
    case DeviceAction::Trust: return QStringLiteral("trust");
    case DeviceAction::Untrust: return QStringLiteral("untrust");
    case DeviceAction::Block: return QStringLiteral("block");
    case DeviceAction::Unblock: return QStringLiteral("unblock");
    case DeviceAction::Rename: return QStringLiteral("rename");
    case DeviceAction::Forget: return QStringLiteral("forget");
    case DeviceAction::None: return {};
    }
    Q_UNREACHABLE();
}

void BluetoothClient::finishDeviceRequest(const QString &error)
{
    ++deviceOperation_;
    deviceConfirmation_.stop();
    confirmingDevice_ = false;
    action_ = DeviceAction::None;
    deviceError_ = error.isEmpty() ? QString{} : tr("%1: %2").arg(pendingDeviceName_, error);
    requestedAlias_.clear();
    pendingAdapterPath_.clear();
    pendingDevicePath_.clear();
    pendingDeviceName_.clear();
    pendingDeviceAddress_.clear();
}

void BluetoothClient::checkDeviceRequest()
{
    if (pendingDevicePath_.isEmpty()) return;
    if (pathFor(deviceAdapter_) != pendingAdapterPath_) {
        finishDeviceRequest(tr("The selected Bluetooth adapter is no longer available."));
        return;
    }
    const bool expired = confirmingDevice_ && !deviceConfirmation_.isActive();
    if (action_ == DeviceAction::Forget) {
        // RemoveDevice may unpair an object or remove it before replying.
        const bool stillPaired = std::any_of(devicesByPath_.cbegin(), devicesByPath_.cend(), [this](const auto &row) {
            return row.value("address") == pendingDeviceAddress_;
        });
        if (confirmingDevice_ && !stillPaired) finishDeviceRequest({});
        else if (expired) finishDeviceRequest(tr("Bluetooth did not confirm that the device was forgotten."));
        return;
    }
    if (uniquePath(devicesByPath_, pendingDeviceAddress_) != pendingDevicePath_) {
        finishDeviceRequest(tr("The device is no longer paired with this adapter."));
        return;
    }
    const auto &row = devicesByPath_.value(pendingDevicePath_);
    const bool changingBlock = action_ == DeviceAction::Block || action_ == DeviceAction::Unblock;
    if (changingBlock || action_ == DeviceAction::Trust || action_ == DeviceAction::Untrust) {
        const auto actual = row.value(changingBlock ? "blocked" : "trusted");
        const bool requested = action_ == DeviceAction::Block || action_ == DeviceAction::Trust;
        if (confirmingDevice_ && actual.isValid() && actual.toBool() == requested) finishDeviceRequest({});
        else if (expired) finishDeviceRequest(changingBlock ? tr("Bluetooth did not confirm the block status.")
                                                           : tr("Bluetooth did not confirm the trust change."));
    } else if (action_ == DeviceAction::Rename) {
        if (confirmingDevice_ && row.value("name") == requestedAlias_) finishDeviceRequest({});
        else if (expired) finishDeviceRequest(tr("Bluetooth did not confirm the new name."));
    } else if (confirmingDevice_ && row.value("connectionKnown").toBool()
               && row.value("connected").toBool() == deviceConnecting()) {
        finishDeviceRequest({});
    } else if (!byPath_.value(pendingAdapterPath_).value("powered").toBool()) {
        finishDeviceRequest(tr("The adapter is off."));
    } else if (expired) {
        finishDeviceRequest(tr("Bluetooth did not confirm the requested connection state."));
    }
}

QString BluetoothClient::devicePathForAction(const QString &adapterAddress, const QString &address) const
{
    if (!available() || loading() || busy() || !pendingDevicePath_.isEmpty() || discoveryOpen()
        || adapterAddress.isEmpty() || adapterAddress != deviceAdapter_ || pathFor(adapterAddress).isEmpty())
        return {};
    return uniquePath(devicesByPath_, address);
}

bool BluetoothClient::setDeviceConnected(const QString &adapterAddress, const QString &address, bool connected)
{
    const auto path = devicePathForAction(adapterAddress, address);
    if (path.isEmpty()) return false;
    const auto radio = byPath_.value(pathFor(adapterAddress));
    if (!radio.value("powered").toBool() || radio.value("blocked").toBool()) return false;
    const auto row = devicesByPath_.value(path);
    if (!row.value("connectionKnown").toBool()
        || row.value("connected").toBool() == connected || (connected && row.value("blocked").toBool()))
        return false;
    auto message = QDBusMessage::createMethodCall(owner_, path, device, connected ? "Connect" : "Disconnect");
    startDeviceRequest(connected ? DeviceAction::Connect : DeviceAction::Disconnect, path, message);
    return true;
}

bool BluetoothClient::setDeviceTrusted(const QString &adapterAddress, const QString &address, bool trusted)
{
    return setDeviceFlag(adapterAddress, address, trusted ? DeviceAction::Trust : DeviceAction::Untrust);
}

bool BluetoothClient::setDeviceBlocked(const QString &adapterAddress, const QString &address, bool blocked)
{
    return setDeviceFlag(adapterAddress, address, blocked ? DeviceAction::Block : DeviceAction::Unblock);
}

bool BluetoothClient::setDeviceFlag(const QString &adapterAddress, const QString &address, DeviceAction action)
{
    const auto path = devicePathForAction(adapterAddress, address);
    if (path.isEmpty()) return false;
    const bool changingBlock = action == DeviceAction::Block || action == DeviceAction::Unblock;
    const bool requested = action == DeviceAction::Block || action == DeviceAction::Trust;
    const auto current = devicesByPath_.value(path).value(changingBlock ? "blocked" : "trusted");
    if (!current.isValid() || current.toBool() == requested) return false;
    auto message = QDBusMessage::createMethodCall(owner_, path, properties, "Set");
    message << device << (changingBlock ? QStringLiteral("Blocked") : QStringLiteral("Trusted"))
            << QVariant::fromValue(QDBusVariant(requested));
    startDeviceRequest(action, path, message);
    return true;
}

static bool validBluetoothName(const QString &name, int maxBytes)
{
    if (!name.isValidUtf16()) return false;
    const auto trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.toUtf8().size() > maxBytes) return false;
    return std::none_of(name.cbegin(), name.cend(), [](QChar ch) {
        return ch.category() == QChar::Other_Control || ch.category() == QChar::Separator_Line
            || ch.category() == QChar::Separator_Paragraph;
    });
}

bool BluetoothClient::validAdapterName(const QString &name) const
{
    // BlueZ reserves the last byte of the local controller name for termination.
    return validBluetoothName(name, 247);
}

bool BluetoothClient::validDeviceName(const QString &name) const
{
    return validBluetoothName(name, 248);
}

bool BluetoothClient::renameDevice(const QString &adapterAddress, const QString &address, const QString &name)
{
    const auto path = devicePathForAction(adapterAddress, address);
    if (path.isEmpty() || !validDeviceName(name)) return false;
    const auto alias = name.trimmed();
    if (devicesByPath_.value(path).value("name") == alias) return false;
    auto message = QDBusMessage::createMethodCall(owner_, path, properties, "Set");
    message << device << QStringLiteral("Alias") << QVariant::fromValue(QDBusVariant(alias));
    requestedAlias_ = alias;
    startDeviceRequest(DeviceAction::Rename, path, message);
    return true;
}

bool BluetoothClient::forgetDevice(const QString &adapterAddress, const QString &address)
{
    const auto path = devicePathForAction(adapterAddress, address);
    if (path.isEmpty()) return false;
    auto message = QDBusMessage::createMethodCall(owner_, pathFor(adapterAddress), adapter, "RemoveDevice");
    message << QDBusObjectPath(path);
    startDeviceRequest(DeviceAction::Forget, path, message);
    return true;
}

void BluetoothClient::startDeviceRequest(DeviceAction action, const QString &path, QDBusMessage message)
{
    const auto row = devicesByPath_.value(path);
    action_ = action;
    pendingAdapterPath_ = pathFor(deviceAdapter_);
    pendingDevicePath_ = path;
    pendingDeviceAddress_ = row.value("address").toString();
    pendingDeviceName_ = row.value("name").toString();
    deviceError_.clear();
    message.setAutoStartService(false);
    message.setInteractiveAuthorizationAllowed(true);
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(message, 120000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, operation = ++deviceOperation_] {
        watch->deleteLater();
        if (operation != deviceOperation_) return;
        const QDBusPendingReply<> reply = *watch;
        const auto reason = reply.error().name();
        if (!reply.isError() || (action_ == DeviceAction::Connect && reason == u"org.bluez.Error.AlreadyConnected")
            || (action_ == DeviceAction::Disconnect && reason == u"org.bluez.Error.NotConnected")
            || (action_ == DeviceAction::Forget && reason == u"org.bluez.Error.DoesNotExist")) {
            confirmingDevice_ = true;
            deviceConfirmation_.start();
        } else if (reply.error().type() == QDBusError::AccessDenied || reason.endsWith(u".NotAuthorized")
                   || reason.endsWith(u".InteractiveAuthorizationRequired")) {
            finishDeviceRequest(tr("Permission to change this device was denied."));
        } else if (action_ == DeviceAction::Trust || action_ == DeviceAction::Untrust) {
            finishDeviceRequest(tr("Could not change trust for this device."));
        } else if (action_ == DeviceAction::Block || action_ == DeviceAction::Unblock) {
            finishDeviceRequest(action_ == DeviceAction::Block ? tr("Could not block the device.")
                                                              : tr("Could not unblock the device."));
        } else if (action_ == DeviceAction::Rename) {
            finishDeviceRequest(tr("Could not rename the device."));
        } else if (action_ == DeviceAction::Forget) {
            finishDeviceRequest(tr("Could not forget the device."));
        } else if (reason == u"org.bluez.Error.InProgress") {
            finishDeviceRequest(tr("Another connection change is already in progress."));
        } else {
            finishDeviceRequest(deviceConnecting() ? tr("Could not connect. Check that the device is on and in range.")
                                                   : tr("Could not disconnect the device."));
        }
        refresh();
    });
    emit changed();
}

} // namespace HyprShelld
