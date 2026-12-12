#include "network_client.h"
#include "network_display_name.h"

#include "iwd_stations.h"
#include "networkd_links.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace HyprShelld {
namespace {
const QString manager = QStringLiteral("org.freedesktop.NetworkManager");
const QString rootPath = QStringLiteral("/org/freedesktop/NetworkManager");
const QString activeInterface = manager + QStringLiteral(".Connection.Active");
const QString deviceInterface = manager + QStringLiteral(".Device");
const QString wirelessInterface = deviceInterface + QStringLiteral(".Wireless");
const QString apInterface = manager + QStringLiteral(".AccessPoint");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString changedSignal = QStringLiteral("PropertiesChanged");
const QString signature = QStringLiteral("sa{sv}as");
const char *changedSlot = SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage));

QString objectPath(const QVariant &value)
{
    return value.value<QDBusObjectPath>().path();
}

} // namespace

void NetworkClient::setActive(bool enabled)
{
    if (active() == enabled) return;
    if (enabled) {
        bus_ = QDBusConnection::systemBus();
        watcher_ = new QDBusServiceWatcher(manager, *bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
                [this](const QString &, const QString &, const QString &next) { setOwner(next); });
        auto *interface = bus_->interface();
        setOwner(interface ? interface->serviceOwner(manager).value() : QString{});
    } else {
        delete watcher_;
        watcher_ = nullptr;
        setOwner({});
        bus_.reset();
    }
    emit activeChanged();
}

void NetworkClient::setOwner(const QString &owner)
{
    const bool fallback = watcher_ && owner.isEmpty();
    if (owner == owner_ && fallback == bool(links_)) return;
    for (auto it = observations_.cbegin(); it != observations_.cend(); ++it)
        disconnectObject(it.key(), it->owner);
    observations_.clear();
    owner_ = owner;
    watchStandalone(fallback);
    refresh();
}

void NetworkClient::watchStandalone(bool enabled)
{
    if (enabled == bool(links_)) return;
    if (enabled) {
        links_ = new NetworkdLinks(*bus_, this);
        connect(links_, &NetworkdLinks::changed, this, &NetworkClient::refresh);
        stations_ = new IwdStations(*bus_, this);
        connect(stations_, &IwdStations::changed, this, &NetworkClient::refresh);
    } else {
        // A reader's own change signal can cause NetworkManager to take precedence.
        disconnect(links_, nullptr, this, nullptr);
        disconnect(stations_, nullptr, this, nullptr);
        links_->deleteLater();
        stations_->deleteLater();
        links_ = nullptr;
        stations_ = nullptr;
    }
}

void NetworkClient::disconnectObject(const Object &object, const QString &owner)
{
    bus_->disconnect(owner, object.first, properties, changedSignal, {object.second}, signature, this, changedSlot);
}

QVariant NetworkClient::read(const QString &path, const QString &interface, const QString &name)
{
    return readProperty(owner_, path, interface, name);
}

QVariant NetworkClient::readProperty(const QString &owner, const QString &path, const QString &interface, const QString &name)
{
    const Object object{path, interface};
    auto it = observations_.find(object);
    if (it != observations_.end() && it->owner != owner) {
        disconnectObject(object, it->owner);
        observations_.erase(it);
        it = observations_.end();
    }
    if (it == observations_.end()) {
        if (!bus_->connect(owner, path, properties, changedSignal, {interface}, signature, this, changedSlot))
            return {};
        it = observations_.insert(object, {.owner = owner, .fields = {}});
    }
    it->needed = true;
    const auto field = it->fields.constFind(name);
    if (field != it->fields.cend()) return field->value;

    const auto request = ++serial_;
    it->fields.insert(name, {request, {}});
    auto call = QDBusMessage::createMethodCall(owner, path, properties, QStringLiteral("Get"));
    call.setAutoStartService(false);
    call << interface << name;
    auto *watcher = new QDBusPendingCallWatcher(bus_->asyncCall(call, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, object, name, request] {
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        watcher->deleteLater();
        auto it = observations_.find(object);
        if (it == observations_.end()) return;
        auto field = it->fields.find(name);
        if (field == it->fields.end() || field->request != request) return;
        field->request = 0;
        field->value = reply.isError() ? QVariant{} : reply.value().variant();
        refresh();
    });
    return {};
}

void NetworkClient::propertiesChanged(const QString &interface, const QVariantMap &values,
                                      const QStringList &invalidated, const QDBusMessage &message)
{
    auto it = observations_.find({message.path(), interface});
    if (it == observations_.end() || it->owner != message.service()) return;
    bool dirty = false;
    for (auto change = values.cbegin(); change != values.cend(); ++change) {
        auto field = it->fields.find(change.key());
        if (field == it->fields.end()) continue;
        *field = {0, change.value()}; // Ignore any older in-flight Get for this field.
        dirty = true;
    }
    for (const auto &key : invalidated)
        if (it->fields.remove(key)) dirty = true;
    if (dirty) refresh();
}

NetworkClient::Snapshot NetworkClient::fallbackConnection()
{
    Snapshot result;
    if (!links_ || !stations_) return result;
    result.kind = links_->kind();
    result.interfaceName = links_->interfaceName();
    result.nativePortal = !result.interfaceName.isEmpty() && (result.kind == u"ethernet" || result.kind == u"wifi" || result.kind == u"other");
    result.context = result.interfaceName;
    if (result.kind == u"ethernet" || result.kind == u"other" || !stations_->available())
        return result;

    const QString stationInterface = QStringLiteral("net.connman.iwd.Station");
    const QString iwdOwner = stations_->owner();
    bool allStatesKnown = true;
    for (const auto &path : stations_->paths()) {
        const auto state = readProperty(iwdOwner, path, stationInterface, QStringLiteral("State")).toString();
        if (state.isEmpty()) allStatesKnown = false;
        if (state != u"connected" && state != u"roaming") continue;
        const auto name = networkDisplayName(readProperty(iwdOwner, path, QStringLiteral("net.connman.iwd.Device"),
                                                   QStringLiteral("Name")).toString());
        if (result.kind == u"wifi" && name != result.interfaceName) continue;
        result.kind = QStringLiteral("wifi");
        result.interfaceName = name;
        const auto network = objectPath(readProperty(iwdOwner, path, stationInterface, QStringLiteral("ConnectedNetwork")));
        if (!network.isEmpty() && network != u"/")
            result.name = networkDisplayName(readProperty(iwdOwner, network, QStringLiteral("net.connman.iwd.Network"),
                                                   QStringLiteral("Name")).toString());
        result.context += u':' + network;
        return result;
    }
    if (result.kind == u"unavailable" && allStatesKnown) result.kind = QStringLiteral("disconnected");
    return result;
}

QString NetworkClient::connectionPath()
{
    const auto primary = objectPath(read(rootPath, manager, QStringLiteral("PrimaryConnection")));
    if (primary != u"/") return primary;

    // A local-only link can be active without owning a default route.
    const auto active = read(rootPath, manager, QStringLiteral("ActiveConnections"));
    if (!active.isValid()) return {};
    bool unresolved = false;
    for (const auto &candidate : qdbus_cast<QList<QDBusObjectPath>>(active)) {
        const auto path = candidate.path();
        if (path.isEmpty() || path == u"/") continue;
        const auto state = read(path, activeInterface, QStringLiteral("State"));
        if (!state.isValid()) {
            unresolved = true;
            continue;
        }
        if (state.toUInt() != 2) continue;
        const auto type = read(path, activeInterface, QStringLiteral("Type")).toString();
        if (type.isEmpty()) unresolved = true;
        if (type == u"802-11-wireless" || type == u"802-3-ethernet") return path;
    }
    return unresolved ? QString{} : QStringLiteral("/");
}

NetworkClient::Snapshot NetworkClient::currentConnection()
{
    Snapshot result;
    if (owner_.isEmpty()) return fallbackConnection();
    const auto primary = connectionPath();
    if (primary.isEmpty()) return result;
    if (primary == u"/") {
        // NetworkManager may be present while standalone iwd or networkd manages the uplink.
        watchStandalone(true);
        result = fallbackConnection();
        if (result.kind == u"unavailable") result.kind = QStringLiteral("disconnected");
        return result;
    }
    watchStandalone(false);
    const auto state = read(primary, activeInterface, QStringLiteral("State"));
    if (state.metaType().id() != QMetaType::UInt || state.toUInt() == 0) return result;
    if (state.toUInt() != 2) { // NM_ACTIVE_CONNECTION_STATE_ACTIVATED
        result.kind = QStringLiteral("disconnected");
        return result;
    }
    const auto type = read(primary, activeInterface, QStringLiteral("Type")).toString();
    if (type.isEmpty()) return result;
    const bool wifi = type == u"802-11-wireless";
    result.kind = wifi ? QStringLiteral("wifi") : type == u"802-3-ethernet" ? QStringLiteral("ethernet") : QStringLiteral("other");
    result.name = networkDisplayName(read(primary, activeInterface, QStringLiteral("Id")).toString());
    const auto devices = qdbus_cast<QList<QDBusObjectPath>>(read(primary, activeInterface, QStringLiteral("Devices")));
    const auto device = devices.value(0).path();
    if (device.isEmpty() || device == u"/") return result;
    result.interfaceName = networkDisplayName(read(device, deviceInterface, QStringLiteral("Interface")).toString());
    result.context = owner_ + primary + device;
    const uint ipv4 = read(device, deviceInterface, QStringLiteral("Ip4Connectivity")).toUInt();
    const uint ipv6 = read(device, deviceInterface, QStringLiteral("Ip6Connectivity")).toUInt();
    if ((ipv4 == 2 || ipv6 == 2) && ipv4 != 4 && ipv6 != 4)
        result.portalEntry = read(rootPath, manager, QStringLiteral("ConnectivityCheckUri")).toString();
    if (!wifi) return result;

    const auto ap = objectPath(read(device, wirelessInterface, QStringLiteral("ActiveAccessPoint")));
    if (ap.isEmpty() || ap == u"/") return result;
    const auto bytes = read(ap, apInterface, QStringLiteral("Ssid")).toByteArray();
    if (bytes.size() <= 32 && bytes.isValidUtf8()) {
        const auto ssid = networkDisplayName(QString::fromUtf8(bytes));
        if (!ssid.isEmpty()) result.name = ssid;
    }
    const auto strength = read(ap, apInterface, QStringLiteral("Strength"));
    if (strength.metaType().id() == QMetaType::UChar && strength.toUInt() <= 100)
        result.strength = strength.toInt();
    return result;
}

void NetworkClient::refresh()
{
    for (auto &observation : observations_) observation.needed = false;
    auto next = currentConnection();
    // Retire subscriptions as soon as the primary connection, device or access point changes.
    for (auto it = observations_.begin(); it != observations_.end();) {
        if (it->needed) {
            ++it;
        } else {
            disconnectObject(it.key(), it->owner);
            it = observations_.erase(it);
        }
    }
    if (next == snapshot_) return;
    snapshot_ = std::move(next);
    emit changed();
}

} // namespace HyprShelld
