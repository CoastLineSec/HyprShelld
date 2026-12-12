#include "iwd_wifi_backend.h"
#include "network_display_name.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVirtualObject>
#include <QPointer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QUuid>
#include <algorithm>

namespace HyprShelld {
namespace {
const QString iwd = QStringLiteral("net.connman.iwd");
const QString station = iwd + QStringLiteral(".Station");
const QString device = iwd + QStringLiteral(".Device");
const QString networkInterface = iwd + QStringLiteral(".Network");
const QString knownNetwork = iwd + QStringLiteral(".KnownNetwork");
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
            {"hiddenSecurityMode", QStringLiteral("auto")}, {"powered", powered}, {"scanning", stationProperties.value("Scanning").toBool()},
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
            {"security", security}, {"known", pathValue(props.value("KnownNetwork"))}, {"saved", props.contains("KnownNetwork")}, {"strength", strength}};
}

QString problem(const QDBusMessage &reply)
{
    const QString name = reply.errorName().section(u'.', -1);
    if (name == u"AccessDenied" || name == u"NotAuthorized")
        return IwdWifiBackend::tr("Permission to manage Wi-Fi was denied.");
    if (name == u"AlreadyProvisioned") return IwdWifiBackend::tr("This hidden network is already saved. Scan and select its saved entry to reconnect.");
    if (name == u"ServiceSetOverlap") return IwdWifiBackend::tr("More than one security type was found for this hidden network.");
    if (name == u"NotHidden") return IwdWifiBackend::tr("Select this network in the nearby network list.");
    if (name == u"NotFound") return IwdWifiBackend::tr("The hidden network could not be found.");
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
    QString owner, network, password, identity;
    std::function<bool()> authorized;
    QString introspect(const QString &) const override
    {
        return QStringLiteral("<interface name='net.connman.iwd.Agent'>"
                              "<method name='RequestPassphrase'><arg type='o' direction='in'/><arg type='s' direction='out'/></method>"
                              "<method name='RequestUserNameAndPassword'><arg type='o' direction='in'/><arg type='s' direction='out'/><arg type='s' direction='out'/></method>"
                              "<method name='RequestUserPassword'><arg type='o' direction='in'/><arg type='s' direction='in'/><arg type='s' direction='out'/></method>"
                              "<method name='Release'/><method name='Cancel'><arg type='s' direction='in'/></method></interface>");
    }
    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &bus) override
    {
        if (msg.interface() != agentInterface) return false;
        if (msg.service() != owner)
            return bus.send(msg.createErrorReply(QDBusError::AccessDenied, QStringLiteral("Unauthorized caller")));
        if (identity.isEmpty() && msg.member() == u"RequestPassphrase" && msg.signature() == u"o" && authorized()
            && pathValue(msg.arguments().first()) == network && !password.isEmpty()) {
            auto reply = msg.createReply(password);
            password.clear();
            return bus.send(reply);
        }
        if (!identity.isEmpty() && !password.isEmpty() && authorized()
            && !msg.arguments().isEmpty() && pathValue(msg.arguments().first()) == network) {
            const bool pair = msg.member() == u"RequestUserNameAndPassword" && msg.signature() == u"o";
            const bool userPassword = msg.member() == u"RequestUserPassword" && msg.signature() == u"os"
                && (msg.arguments()[1].toString().isEmpty() || msg.arguments()[1].toString() == identity);
            if (pair || userPassword) {
                const auto reply = msg.createReply(pair ? QVariantList{identity, password} : QVariantList{password});
                password.clear();
                return bus.send(reply);
            }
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

IwdWifiBackend::IwdWifiBackend(const QDBusConnection &bus, QObject *parent) : WifiBackend(parent), bus_(bus), links_(bus, this, QStringLiteral("/sys/class/net"), true)
{
    connect(&links_, &NetworkdLinks::changed, this, [this] {
        checkWiredTarget();
        updateRows();
    });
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
            checkWiredTarget();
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
    if (busy && !targetStation_.isEmpty()) finish(tr("The wireless service changed during the request."));
    owner_ = owner;
    stations_.clear();
    found_.clear();
    known_.clear();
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
    if (interface == station || interface == device || interface == networkInterface || interface == knownNetwork || interface == networkdLink) invalidate();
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
        QMap<QString, QVariantMap> stations, networks, profiles;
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
                const auto dev = interfaces.value(device);
                if ((interfaces.contains(station) || dev.value("Mode") == QStringLiteral("station"))
                    && !dev.value("Name").toString().isEmpty()) {
                    auto row = stationRow(id, interfaces.value(device), interfaces.value(station));
                    row["hasStation"] = interfaces.contains(station);
                    const auto previous = stations_.value(id);
                    if (!networkdOwner_.isEmpty() && row.value("connected").toBool() && previous.value("connected").toBool()
                        && row.value("network") == previous.value("network") && row.value("name") == previous.value("name"))
                        row["state"] = previous.value("state");
                    stations.insert(id, std::move(row));
                }
                if (interfaces.contains(knownNetwork)) {
                    const auto info = interfaces.value(knownNetwork);
                    if (info.contains("AutoConnect") && !info.value("Name").toString().isEmpty())
                        profiles[id] = {{"id", id}, {"name", networkDisplayName(info.value("Name").toString())},
                            {"security", info.value("Type")}, {"autoConnect", info.value("AutoConnect").toBool()}};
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
        known_ = std::move(profiles);
        if (busy && !management_ && !allowed(targetStation_)) finish(tr("The selected wireless adapter is unavailable."));
        updateRows();
        if (error != previousError) emit changed();
        for (const auto &[id, row] : stations_.asKeyValueRange()) {
            if (!allowed(id)) continue;
            if (row.value("connected").toBool() && !networkdOwner_.isEmpty())
                readAddressState(id, row.value("name").toString(), revision);
            if (row.value("powered").toBool() && row.value("hasStation").toBool()) readSignalStrength(id, revision);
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
    checkWiredTarget();
    if (busy && !management_ && !allowed(targetStation_)) finish(tr("Another provider now manages the wireless adapter."));
    updateRows();
}

void IwdWifiBackend::updateRows()
{
    QVariantList devices, networksNow, radioRows, saved, wiredRows;
    for (const auto &v : links_.wiredLinks()) {
        if (!excluded_.contains(QStringLiteral("*")) && !excluded_.contains(v.toMap().value("name").toString()))
            wiredRows.append(v);
    }
    for (const auto &[id, row] : stations_.asKeyValueRange()) {
        if (!allowed(id)) continue;
        devices << row;
        radioRows << QVariantMap{{"id", id}, {"name", row.value("name")}, {"interfaceName", row.value("name")},
            {"enabled", row.value("powered")}, {"canToggle", true}};
    }
    for (const auto &network : std::as_const(found_)) {
        const auto id = network.value("adapter").toString();
        if (!allowed(id)) continue;
        auto row = network;
        const auto stationRow = stations_.value(id);
        row["connected"] = stationRow.value("connected").toBool() && stationRow.value("network") == row.value("id");
        networksNow << row;
    }
    if (canManageSaved()) {
        for (auto row : known_) {
            bool connected = false;
            for (const auto &entry : networksNow) {
                const auto network = entry.toMap();
                if (network.value("known") == row.value("id") && network.value("connected").toBool()) {
                    connected = true;
                    break;
                }
            }
            row["connected"] = connected;
            saved.append(row);
        }
    }
    if (adapters != devices || networks != networksNow || radios != radioRows
        || savedNetworks != saved || wired != wiredRows) {
        radios = std::move(radioRows);
        savedNetworks = std::move(saved);
        wired = std::move(wiredRows);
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
    if (enrollment_) { enrollment_->kill(); enrollment_.clear(); }
    clearAgent();
    targetStation_.clear();
    targetNetwork_.clear();
    hiddenSsid_.clear();
    hiddenCancellation_ = false;
    management_ = false;
    wiredRequest_.clear();
    wiredOwner_.clear();
    wiredName_.clear();
    wiredIndex_ = 0;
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
    const bool hidden = !hiddenSsid_.isEmpty();
    request(owner_, hidden ? targetStation_ : targetNetwork_, hidden ? station : networkInterface,
            hidden ? QStringLiteral("ConnectHiddenNetwork") : QStringLiteral("Connect"),
            hidden ? QVariantList{hiddenSsid_} : QVariantList{}, [this, serial = operation_](const QDBusMessage &reply) {
        if (serial != operation_) return;
        if (hiddenCancellation_ && reply.type() == QDBusMessage::ReplyMessage)
            cancelJoinedNetwork();
        else if (hiddenCancellation_) finish();
        else completeAction(reply);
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
    registerAgent(security == u"personal" ? password : QString());
}

void IwdWifiBackend::joinEnterprise(const QString &adapter, const QString &network, const QVariantMap &credentials)
{
    if (!begin(adapter, tr("Signing in to the enterprise network…"))) return;
    const auto row = found_.value(network);
    if (row.value("adapter") != adapter || row.value("security").toString() != u"enterprise"
        || credentials.value("identity").toString().trimmed().isEmpty() || credentials.value("password").toString().isEmpty()) {
        finish(tr("Select the enterprise network and enter your sign-in details.")); return;
    }
    targetNetwork_ = network;
    const QString identity = credentials.value("identity").toString();
    const QString password = credentials.value("password").toString();
    if (row.value("saved").toBool()) {
        if (credentials.contains("ca")) { finish(tr("The saved network changed. Select it again.")); return; }
        registerAgent(password, identity);
        return;
    }
    if (!canManageSaved() || !credentials.contains("ca")) {
        finish(tr("This iwd profile cannot be created while another service manages its adapters.")); return;
    }
    const QJsonObject request{{"owner",owner_},{"station",adapter},{"network",network},
        {"method",credentials.value("method").toString()},{"server",credentials.value("server").toString()},
        {"ca",QString::fromLatin1(credentials.value("ca").toByteArray().toBase64())}};
    auto *process = new QProcess(this);
    enrollment_ = process;
    const auto serial = operation_;
    connect(process, &QProcess::started, process, [process, request] {
        process->write(QJsonDocument(request).toJson(QJsonDocument::Compact));
        process->closeWriteChannel();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, serial](QProcess::ProcessError problem) {
        if (problem != QProcess::FailedToStart) return;
        process->deleteLater();
        if (serial == operation_) finish(tr("Could not start enterprise Wi-Fi authorization."));
    });
    connect(process, &QProcess::finished, this, [this, process, serial, identity, password](int code, QProcess::ExitStatus state) {
        process->deleteLater();
        if (serial != operation_) return;
        enrollment_.clear();
        if (state != QProcess::NormalExit || code != 0) {
            finish(code == 126 ? tr("Enterprise enrollment was cancelled.")
                               : tr("Could not enroll this network. Check authorization and whether a profile already exists."));
            return;
        }
        awaitEnterpriseProfile(serial, 40, identity, password);
    });
    process->start(QStringLiteral("/usr/bin/pkexec"), {QStringLiteral(HYPRSHELLD_IWD_ENROLL)});
    QTimer::singleShot(120000, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
}

void IwdWifiBackend::awaitEnterpriseProfile(quint64 serial, int attempts, const QString &identity, const QString &password)
{
    if (serial != operation_) return;
    if (!allowed(targetStation_) || !found_.contains(targetNetwork_) || !canManageSaved()) {
        finish(tr("The Wi-Fi adapter or network changed during enrollment.")); return;
    }
    if (found_.value(targetNetwork_).value("saved").toBool()) {
        registerAgent(password, identity);
        return;
    }
    if (!attempts) { finish(tr("The profile was created. Scan again when iwd has loaded it.")); return; }
    invalidate();
    QTimer::singleShot(125, this, [this, serial, attempts, identity, password] {
        awaitEnterpriseProfile(serial, attempts - 1, identity, password);
    });
}

void IwdWifiBackend::registerAgent(const QString &password, const QString &identity)
{
    agentPath_ = "/org/hyprshelld/WifiAgent/a" + QUuid::createUuid().toString(QUuid::Id128);
    agent_ = std::make_unique<IwdWifiAgent>();
    agent_->owner = owner_;
    agent_->network = targetNetwork_;
    agent_->password = password;
    agent_->identity = identity;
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

void IwdWifiBackend::joinHidden(const QString &adapter, const QString &ssid, const QString &security,
                                const QString &password)
{
    if (!begin(adapter, tr("Looking for the hidden network"))) return;
    if (ssid.isEmpty() || ssid.contains(QChar::Null) || ssid.toUtf8().size() > 32 || security != u"auto") {
        finish(tr("iwd needs a network name of up to 32 bytes and detects hidden network security automatically."));
        return;
    }
    hiddenSsid_ = ssid;
    // iwd identifies a discovered BSS network by station, raw SSID hex and
    // security type. A credential request can arrive before inventory refresh.
    targetNetwork_ = adapter + u'/' + QString::fromLatin1(ssid.toUtf8().toHex()) + QStringLiteral("_psk");
    registerAgent(password);
}

void IwdWifiBackend::startManagement(const QString &label)
{
    ++operation_;
    management_ = true;
    busy = true;
    error.clear();
    status = label;
    emit changed();
}

void IwdWifiBackend::completeAction(const QDBusMessage &reply)
{
    finish(reply.type() == QDBusMessage::ErrorMessage ? problem(reply) : QString());
}

void IwdWifiBackend::setRadioEnabled(const QString &id, bool enabled)
{
    if (busy) return;
    if (!allowed(id)) {
        finish(tr("The selected Wi-Fi radio is no longer available."));
        return;
    }
    targetStation_ = id;
    startManagement(tr("Changing Wi-Fi radio power"));
    request(owner_, id, properties, "Set", {device, QStringLiteral("Powered"), QVariant::fromValue(QDBusVariant(enabled))},
            [this, serial = operation_](const auto &reply) { if (operation_ == serial) completeAction(reply); });
}

bool IwdWifiBackend::canManageSaved() const
{
    // KnownNetwork objects belong to the daemon, not to a station. If even one
    // iwd station is claimed by NM, its saved credentials can share this store.
    return !stations_.isEmpty() && std::all_of(stations_.keyBegin(), stations_.keyEnd(),
        [this](const QString &id) { return allowed(id); });
}

void IwdWifiBackend::savedAction(const QString &id, const QString &member, const QVariantList &args)
{
    if (busy) return;
    if (!known_.contains(id) || !canManageSaved()) {
        finish(tr("This saved network is unavailable or shared with another network manager."));
        return;
    }
    startManagement(tr("Updating saved network"));
    request(owner_, id, args.isEmpty() ? knownNetwork : properties, member, args,
            [this, serial = operation_](const auto &reply) { if (operation_ == serial) completeAction(reply); });
}

void IwdWifiBackend::setAutoConnect(const QString &id, bool enabled)
{
    savedAction(id, QStringLiteral("Set"),
                {knownNetwork, QStringLiteral("AutoConnect"), QVariant::fromValue(QDBusVariant(enabled))});
}

void IwdWifiBackend::forgetNetwork(const QString &id)
{
    savedAction(id, QStringLiteral("Forget"), {});
}

void IwdWifiBackend::checkWiredTarget()
{
    if (!wiredRequest_) return;
    const bool managed = std::any_of(links_.wiredLinks().cbegin(), links_.wiredLinks().cend(), [this](const QVariant &item) {
        const auto row = item.toMap();
        return row.value("id").toInt() == wiredIndex_ && row.value("name") == wiredName_;
    });
    if (managed && networkdOwner_ == wiredOwner_ && !excluded_.contains(QStringLiteral("*"))
        && !excluded_.contains(wiredName_) && links_.matchesWiredDevice(wiredIndex_, wiredName_)) return;
    auto process = wiredRequest_;
    finish(tr("The Ethernet link or its network manager changed during the request."));
    process->kill();
}

void IwdWifiBackend::setWiredConnected(const QString &id, bool connected)
{
    if (busy) return;
    const auto row = std::find_if(wired.cbegin(), wired.cend(), [&](const QVariant &item) {
        return item.toMap().value("id") == id;
    });
    if (row == wired.cend() || networkdOwner_.isEmpty()
        || !links_.matchesWiredDevice(id.toInt(), row->toMap().value("name").toString())) {
        finish(tr("The selected Ethernet link is no longer managed by networkd."));
        return;
    }
    const QString name = row->toMap().value("name").toString();
    startManagement(connected ? tr("Bringing the Ethernet link up") : tr("Bringing the Ethernet link down"));
    // networkctl uses networkd's authorized Varlink Up/Down methods. A
    // validated numeric index is a single exact link (networkctl accepts globs).
    auto *process = new QProcess(this);
    wiredRequest_ = process;
    wiredOwner_ = networkdOwner_;
    wiredIndex_ = id.toInt();
    wiredName_ = name;
    process->setStandardInputFile(QProcess::nullDevice());
    QTimer::singleShot(120000, process, [process] {
        if (process->state() != QProcess::NotRunning) process->kill();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, serial = operation_](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart) return;
        process->deleteLater();
        if (serial == operation_) finish(tr("Could not run networkctl to change the Ethernet link."));
    });
    connect(process, &QProcess::finished, this,
        [this, process, serial = operation_](int code, QProcess::ExitStatus state) {
            process->deleteLater();
            checkWiredTarget();
            if (serial != operation_) return;
            if (state != QProcess::NormalExit || code != 0) {
                finish(tr("networkd could not change the Ethernet link. Check its policy and authorization."));
                return;
            }
            links_.requestRefresh();
            finish();
        });
    process->start(QStringLiteral("/usr/bin/networkctl"), {QStringLiteral("--no-pager"),
        connected ? QStringLiteral("up") : QStringLiteral("down"), id});
}

void IwdWifiBackend::cancel()
{
    if (!busy) return;
    // A submitted one-shot preference or link change stays reserved until its reply.
    if (management_ || hiddenCancellation_) return;
    if (!connectSent_ || !allowed(targetStation_)) {
        finish();
        return;
    }
    if (!hiddenSsid_.isEmpty()) {
        hiddenCancellation_ = true;
        clearAgent();
        status = tr("Cancelling");
        emit changed();
        // During its directed scan iwd can still be on an unrelated network.
        // Wait for our request and disconnect only its confirmed result.
        return;
    }
    cancelJoinedNetwork();
}

void IwdWifiBackend::cancelJoinedNetwork()
{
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
        const auto current = reply.signature() == u"v"
            ? pathValue(reply.arguments().first().value<QDBusVariant>().variant()) : QString();
        const bool hiddenOpen = !hiddenSsid_.isEmpty() && current == adapter + u'/'
            + QString::fromLatin1(hiddenSsid_.toUtf8().toHex()) + QStringLiteral("_open");
        if (allowed(adapter) && (current == network || hiddenOpen)) {
            request(owner_, adapter, station, "Disconnect", {}, [this, serial](const QDBusMessage &r) {
                if (serial == operation_) finish(r.type() == QDBusMessage::ErrorMessage ? problem(r) : QString());
            });
        } else finish();
    });
}

} // namespace HyprShelld
