#include "iwd_wifi_backend.h"
#include "network_display_name.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVirtualObject>
#include <QPointer>
#include <QUuid>

namespace HyprShelld {
namespace {
const QString iwd = QStringLiteral("net.connman.iwd");
const QString station = iwd + QStringLiteral(".Station");
const QString device = iwd + QStringLiteral(".Device");
const QString networkInterface = iwd + QStringLiteral(".Network");
const QString agentInterface = iwd + QStringLiteral(".Agent");
const QString agentManager = iwd + QStringLiteral(".AgentManager");
const QString managerPath = QStringLiteral("/net/connman/iwd");
const QString objectManager = QStringLiteral("org.freedesktop.DBus.ObjectManager");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString networkd = QStringLiteral("org.freedesktop.network1");
const QString networkdLink = networkd + QStringLiteral(".Link");

QDBusMessage method(const QString &owner, const QString &path, const QString &iface, const QString &member,
                    const QVariantList &arguments = {})
{
    auto call = QDBusMessage::createMethodCall(owner, path, iface, member);
    call.setAutoStartService(false);
    call.setArguments(arguments);
    return call;
}

QString pathValue(const QVariant &value)
{
    return value.value<QDBusObjectPath>().path();
}

QVariantMap stationRow(const QString &path, const QVariantMap &deviceProperties, const QVariantMap &stationProperties)
{
    const QString state = stationProperties.value("State").toString();
    const bool connected = state == u"connected" || state == u"roaming";
    const bool powered = deviceProperties.value("Powered", true).toBool();
    QString label = IwdWifiBackend::tr("Disconnected");
    if (!powered) label = IwdWifiBackend::tr("Wi-Fi is off");
    else if (connected) label = IwdWifiBackend::tr("Associated");
    else if (state == u"connecting") label = IwdWifiBackend::tr("Connecting");
    else if (state == u"disconnecting") label = IwdWifiBackend::tr("Disconnecting");
    return {{"id", path}, {"name", deviceProperties.value("Name")}, {"connected", connected}, {"state", label},
            {"powered", powered}, {"scanning", stationProperties.value("Scanning").toBool()},
            {"network", pathValue(stationProperties.value("ConnectedNetwork"))}};
}

QVariantMap networkRow(const QString &path, const QVariantMap &props, const QVariant &strength)
{
    const QString type = props.value("Type").toString();
    QString security = QStringLiteral("unsupported");
    if (type == u"psk") security = QStringLiteral("personal");
    else if (type == u"open") security = QStringLiteral("open");
    else if (type == u"8021x") security = QStringLiteral("enterprise");
    const QString name = networkDisplayName(props.value("Name").toString());
    return {{"id", path}, {"adapter", pathValue(props.value("Device"))}, {"name", name},
            {"security", security}, {"saved", props.contains("KnownNetwork")}, {"strength", strength}};
}

QString problem(const QDBusMessage &reply)
{
    const QString name = reply.errorName().section(u'.', -1);
    if (name == u"AccessDenied" || name == u"NotAuthorized")
        return IwdWifiBackend::tr("Permission to manage Wi-Fi was denied.");
    if (name == u"Busy" || name == u"InProgress") return IwdWifiBackend::tr("The adapter is busy. Try again.");
    if (name == u"Aborted" || name == u"Canceled") return IwdWifiBackend::tr("The Wi-Fi request was cancelled.");
    if (name == u"NotConfigured" || name == u"NoAgent") return IwdWifiBackend::tr("Wi-Fi credentials are required.");
    if (name == u"Failed") return IwdWifiBackend::tr("The Wi-Fi request failed. Check the password and signal, then retry.");
    return IwdWifiBackend::tr("The Wi-Fi request failed (%1).").arg(name);
}
}

// Only the selected network on the initiating iwd connection may receive this passphrase.
class IwdWifiAgent final : public QDBusVirtualObject {
public:
    QString owner, network, password;
    std::function<bool()> authorized;
    QString introspect(const QString &) const override
    {
        return QStringLiteral("<interface name='net.connman.iwd.Agent'>"
                              "<method name='RequestPassphrase'><arg type='o' direction='in'/><arg type='s' direction='out'/></method>"
                              "<method name='Release'/><method name='Cancel'><arg type='s' direction='in'/></method></interface>");
    }
    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &bus) override
    {
        if (msg.interface() != agentInterface) return false;
        if (msg.service() != owner)
            return bus.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Unauthorized caller")));
        if (msg.member() == u"RequestPassphrase" && msg.signature() == u"o" && authorized()
            && pathValue(msg.arguments().first()) == network && !password.isEmpty()) {
            auto reply = msg.createReply(password);
            password.clear();
            return bus.send(reply);
        }
        if ((msg.member() == u"Release" && msg.signature().isEmpty())
            || (msg.member() == u"Cancel" && msg.signature() == u"s")) {
            password.clear();
            return !msg.isReplyRequired() || bus.send(msg.createReply());
        }
        return bus.send(msg.createErrorReply(iwd + QStringLiteral(".Agent.Error.Canceled"),
                                             QStringLiteral("No credentials available for this request")));
    }
};

IwdWifiBackend::IwdWifiBackend(const QDBusConnection &bus, QObject *parent) : WifiBackend(parent), bus_(bus)
{
    refreshTimer_.setSingleShot(true);
    refreshTimer_.setInterval(20);
    connect(&refreshTimer_, &QTimer::timeout, this, &IwdWifiBackend::refresh);
    auto *watcher = new QDBusServiceWatcher(iwd, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    watcher->addWatchedService(networkd);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &name, const QString &previous, const QString &owner) {
        if (name == iwd) {
            watchOwner(owner);
        } else {
            if (!previous.isEmpty()) bus_.disconnect(previous, {}, properties, "PropertiesChanged", this, SLOT(propertiesChanged(QString)));
            networkdOwner_ = owner;
            if (!owner.isEmpty()) bus_.connect(owner, {}, properties, "PropertiesChanged", this, SLOT(propertiesChanged(QString)));
            invalidate();
        }
    });
    if (auto *iface = bus_.interface()) {
        networkdOwner_ = iface->serviceOwner(networkd).value();
        if (!networkdOwner_.isEmpty()) bus_.connect(networkdOwner_, {}, properties, "PropertiesChanged", this, SLOT(propertiesChanged(QString)));
        watchOwner(iface->serviceOwner(iwd).value());
    }
}

IwdWifiBackend::~IwdWifiBackend() { clearAgent(); }

void IwdWifiBackend::watchOwner(const QString &owner)
{
    if (owner_ == owner) return;
    if (!owner_.isEmpty()) {
        bus_.disconnect(owner_, "/", objectManager, "InterfacesAdded", this, SLOT(invalidate()));
        bus_.disconnect(owner_, "/", objectManager, "InterfacesRemoved", this, SLOT(invalidate()));
        bus_.disconnect(owner_, {}, properties, "PropertiesChanged", this, SLOT(propertiesChanged(QString)));
    }
    if (busy) finish(tr("The wireless service changed during the request."));
    owner_ = owner;
    stations_.clear();
    found_.clear();
    updateRows();
    if (!owner_.isEmpty()) {
        bus_.connect(owner_, "/", objectManager, "InterfacesAdded", this, SLOT(invalidate()));
        bus_.connect(owner_, "/", objectManager, "InterfacesRemoved", this, SLOT(invalidate()));
        bus_.connect(owner_, {}, properties, "PropertiesChanged", this, SLOT(propertiesChanged(QString)));
    }
    invalidate();
}

void IwdWifiBackend::propertiesChanged(const QString &interface)
{
    if (interface == station || interface == device || interface == networkInterface || interface == networkdLink) invalidate();
}

void IwdWifiBackend::invalidate()
{
    ++revision_;
    if (!refreshTimer_.isActive()) refreshTimer_.start();
}

void IwdWifiBackend::request(const QString &owner, const QString &path, const QString &interface, const QString &member,
                             const QVariantList &args, Callback callback, int timeout)
{
    auto *pending = new QDBusPendingCallWatcher(bus_.asyncCall(method(owner, path, interface, member, args), timeout), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [pending, callback = std::move(callback)] {
        const auto reply = pending->reply();
        pending->deleteLater();
        callback(reply);
    });
}

void IwdWifiBackend::refresh()
{
    if (owner_.isEmpty()) return;
    request(owner_, "/", objectManager, "GetManagedObjects", {}, [this, revision = revision_](const QDBusMessage &reply) {
        if (revision != revision_) return;
        QMap<QString, QVariantMap> stations, networks;
        const QString previousError = error;
        if (reply.signature() == u"a{oa{sa{sv}}}") {
            const QDBusArgument objects = reply.arguments().first().value<QDBusArgument>();
            objects.beginMap();
            while (!objects.atEnd()) {
                objects.beginMapEntry();
                QDBusObjectPath path;
                objects >> path;
                const QString id = path.path();
                QMap<QString, QVariantMap> interfaces;
                objects >> interfaces;
                objects.endMapEntry();
                if (interfaces.contains(station) && !interfaces.value(device).value("Name").toString().isEmpty()) {
                    auto row = stationRow(id, interfaces.value(device), interfaces.value(station));
                    const auto previous = stations_.value(id);
                    if (!networkdOwner_.isEmpty() && row.value("connected").toBool() && previous.value("connected").toBool()
                        && row.value("network") == previous.value("network") && row.value("name") == previous.value("name"))
                        row["state"] = previous.value("state");
                    stations.insert(id, std::move(row));
                }
                if (interfaces.contains(networkInterface))
                    networks[id] = networkRow(id, interfaces.value(networkInterface), found_.value(id).value("strength", -1));
            }
            objects.endMap();
            if (!discoveryError_.isEmpty() && error == discoveryError_) error.clear();
            discoveryError_.clear();
        } else if (reply.type() == QDBusMessage::ErrorMessage) {
            discoveryError_ = problem(reply);
            error = discoveryError_;
        }
        stations_ = std::move(stations);
        found_ = std::move(networks);
        if (busy && !allowed(targetStation_)) finish(tr("The selected wireless adapter is unavailable."));
        updateRows();
        if (error != previousError) emit changed();
        for (const auto &[id, row] : stations_.asKeyValueRange()) {
            if (!allowed(id)) continue;
            if (row.value("connected").toBool() && !networkdOwner_.isEmpty())
                readAddressState(id, row.value("name").toString(), revision);
            if (row.value("powered").toBool()) readSignalStrength(id, revision);
        }
    });
}

void IwdWifiBackend::readSignalStrength(const QString &id, quint64 revision)
{
    request(owner_, id, station, "GetOrderedNetworks", {}, [this, revision](const QDBusMessage &r) {
        if (revision != revision_ || r.signature() != u"a(on)") return;
        const auto rows = r.arguments().first().value<QDBusArgument>();
        rows.beginArray();
        while (!rows.atEnd()) {
            rows.beginStructure();
            QDBusObjectPath path;
            qint16 signal;
            rows >> path >> signal;
            rows.endStructure();
            auto it = found_.find(path.path());
            if (it != found_.end()) it.value()["strength"] = qBound(0, (int(signal) + 10000) / 50, 100);
        }
        rows.endArray();
        updateRows();
    });
}

void IwdWifiBackend::readAddressState(const QString &adapter, const QString &name, quint64 revision)
{
    request(networkdOwner_, "/org/freedesktop/network1", networkd + ".Manager", "GetLinkByName", {name},
            [this, adapter, revision](const QDBusMessage &r) {
        if (revision != revision_) return;
        if (r.signature() != u"io") {
            stations_[adapter]["state"] = tr("Associated");
            updateRows();
            return;
        }
        request(networkdOwner_, pathValue(r.arguments().at(1)), properties, "GetAll", {networkdLink},
                [this, adapter, revision](const QDBusMessage &reply) {
            if (revision != revision_) return;
            const auto props = reply.signature() == u"a{sv}" ? qdbus_cast<QVariantMap>(reply.arguments().first()) : QVariantMap{};
            const auto admin = props.value("AdministrativeState").toString();
            const auto address = props.value("AddressState").toString();
            QString label = tr("Associated");
            if (admin != u"unmanaged" && admin != u"pending") {
                if (address == u"routable") label = tr("Connected");
                else if (admin == u"failed") label = tr("Address configuration failed");
                else if (admin == u"configuring") label = tr("Obtaining an address");
                else if (address == u"degraded") label = tr("Local connection");
            }
            stations_[adapter]["state"] = label;
            updateRows();
        });
    });
}

bool IwdWifiBackend::allowed(const QString &adapter) const
{
    const auto it = stations_.constFind(adapter);
    return !owner_.isEmpty() && it != stations_.cend() && !excluded_.contains(QStringLiteral("*"))
        && !excluded_.contains(it.value().value("name").toString());
}

void IwdWifiBackend::setExcludedInterfaces(const QStringList &names)
{
    if (excluded_ == names) return;
    excluded_ = names;
    if (busy && !allowed(targetStation_)) finish(tr("Another provider now manages the wireless adapter."));
    updateRows();
}

void IwdWifiBackend::updateRows()
{
    QVariantList devices, networksNow;
    for (const auto &[id, row] : stations_.asKeyValueRange()) {
        if (allowed(id)) devices << row;
    }
    for (const auto &network : std::as_const(found_)) {
        const auto id = network.value("adapter").toString();
        if (!allowed(id)) continue;
        auto row = network;
        const auto stationRow = stations_.value(id);
        row["connected"] = stationRow.value("connected").toBool() && stationRow.value("network") == row.value("id");
        networksNow << row;
    }
    if (adapters != devices || networks != networksNow) {
        adapters = std::move(devices);
        networks = std::move(networksNow);
        emit changed();
    }
}

bool IwdWifiBackend::begin(const QString &adapter, const QString &label)
{
    if (busy) return false;
    error.clear();
    if (!allowed(adapter) || !stations_.value(adapter).value("powered").toBool()) {
        error = tr("The selected Wi-Fi adapter is unavailable or switched off.");
        emit changed();
        return false;
    }
    ++operation_;
    busy = true;
    targetStation_ = adapter;
    status = label;
    emit changed();
    return true;
}

void IwdWifiBackend::clearAgent()
{
    if (agentPath_.isEmpty()) return;
    bus_.unregisterObject(agentPath_);
    if (agentRegistered_ && !owner_.isEmpty())
        bus_.asyncCall(method(owner_, managerPath, agentManager, "UnregisterAgent",
                              {QVariant::fromValue(QDBusObjectPath(agentPath_))}));
    agentRegistered_ = false;
    agent_.reset();
    agentPath_.clear();
}

void IwdWifiBackend::finish(const QString &failure)
{
    ++operation_;
    clearAgent();
    targetStation_.clear();
    targetNetwork_.clear();
    connectSent_ = false;
    busy = false;
    status.clear();
    error = failure;
    emit changed();
    invalidate();
}

void IwdWifiBackend::scan(const QString &adapter)
{
    if (!begin(adapter, tr("Scanning for Wi-Fi networks"))) return;
    request(owner_, adapter, station, "Scan", {}, [this, serial = operation_](const QDBusMessage &reply) {
        if (serial == operation_) finish(reply.type() == QDBusMessage::ErrorMessage ? problem(reply) : QString());
    });
}

void IwdWifiBackend::disconnectWifi(const QString &adapter)
{
    if (!begin(adapter, tr("Disconnecting"))) return;
    request(owner_, adapter, station, "Disconnect", {}, [this, serial = operation_](const QDBusMessage &reply) {
        if (serial == operation_) finish(reply.type() == QDBusMessage::ErrorMessage ? problem(reply) : QString());
    });
}

void IwdWifiBackend::connectNetwork()
{
    if (!allowed(targetStation_)) {
        finish(tr("The selected Wi-Fi adapter is unavailable."));
        return;
    }
    connectSent_ = true;
    request(owner_, targetNetwork_, networkInterface, "Connect", {}, [this, serial = operation_](const QDBusMessage &reply) {
        if (serial == operation_) finish(reply.type() == QDBusMessage::ErrorMessage ? problem(reply) : QString());
    }, 120000);
}

void IwdWifiBackend::join(const QString &adapter, const QString &network, const QString &password)
{
    if (!begin(adapter, tr("Connecting"))) return;
    const auto row = found_.value(network);
    const QString security = row.value("security").toString();
    const bool provisioned = row.value("saved").toBool();
    if (row.value("adapter") != adapter
        || (security != u"personal" && security != u"open" && !(security == u"enterprise" && provisioned))) {
        finish(tr("This Wi-Fi network is unavailable or requires a different authentication method."));
        return;
    }
    targetNetwork_ = network;
    if (security == u"open") {
        connectNetwork();
        return;
    }
    if (security == u"personal" && password.isEmpty() && !provisioned) {
        finish(tr("Enter the Wi-Fi password to connect."));
        return;
    }
    agentPath_ = "/org/hyprshelld/WifiAgent/a" + QUuid::createUuid().toString(QUuid::Id128);
    agent_ = std::make_unique<IwdWifiAgent>();
    agent_->owner = owner_;
    agent_->network = network;
    if (security == u"personal") agent_->password = password;
    agent_->authorized = [this, serial = operation_] {
        return operation_ == serial && connectSent_ && allowed(targetStation_);
    };
    if (!bus_.registerVirtualObject(agentPath_, agent_.get())) {
        finish(tr("Could not prepare the Wi-Fi credential request."));
        return;
    }
    const QVariantList args{QVariant::fromValue(QDBusObjectPath(agentPath_))};
    // iwd associates agents with the caller's bus name. A rejected registration
    // must never unregister a different agent already using that connection.
    // Finish a successful registration even if the initiating view has closed.
    auto *registration = new QDBusPendingCallWatcher(bus_.asyncCall(
        method(owner_, managerPath, agentManager, "RegisterAgent", args), 5000));
    connect(registration, &QDBusPendingCallWatcher::finished, registration,
            [self = QPointer(this), bus = bus_, owner = owner_, args, serial = operation_, registration] {
        const auto reply = registration->reply();
        registration->deleteLater();
        if (!self || self->operation_ != serial) {
            if (reply.type() == QDBusMessage::ReplyMessage)
                bus.asyncCall(method(owner, managerPath, agentManager, "UnregisterAgent", args));
            return;
        }
        if (reply.type() == QDBusMessage::ErrorMessage) {
            self->finish(problem(reply));
            return;
        }
        self->agentRegistered_ = true;
        self->connectNetwork();
    });
}

void IwdWifiBackend::cancel()
{
    if (!busy) return;
    if (!connectSent_ || !allowed(targetStation_)) {
        finish();
        return;
    }
    // Disconnect belongs to a station. Check its current network before interrupting a join.
    const QString adapter = targetStation_;
    const QString network = targetNetwork_;
    const auto serial = ++operation_;
    clearAgent();
    status = tr("Cancelling");
    emit changed();
    request(owner_, adapter, properties, "Get", {station, QStringLiteral("ConnectedNetwork")},
            [this, adapter, network, serial](const QDBusMessage &reply) {
        if (operation_ != serial) return;
        if (allowed(adapter) && reply.signature() == u"v"
            && pathValue(reply.arguments().first().value<QDBusVariant>().variant()) == network) {
            request(owner_, adapter, station, "Disconnect", {}, [this, serial](const QDBusMessage &r) {
                if (serial == operation_) finish(r.type() == QDBusMessage::ErrorMessage ? problem(r) : QString());
            });
        } else finish();
    });
}

} // namespace HyprShelld
