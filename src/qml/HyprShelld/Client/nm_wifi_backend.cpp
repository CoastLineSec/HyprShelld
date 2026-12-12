#include "nm_wifi_backend.h"

#include "network_display_name.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QPointer>
#include <pwd.h>
#include <unistd.h>
#include <utility>

namespace HyprShelld {
namespace {

const QString nm = QStringLiteral("org.freedesktop.NetworkManager");
const QString managerPath = QStringLiteral("/org/freedesktop/NetworkManager");
const QString basePath = QStringLiteral("/org/freedesktop");
const QString objectManager = QStringLiteral("org.freedesktop.DBus.ObjectManager");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString deviceIface = nm + QStringLiteral(".Device");
const QString wireless = deviceIface + QStringLiteral(".Wireless");
const QString apIface = nm + QStringLiteral(".AccessPoint");
const QString activeIface = nm + QStringLiteral(".Connection.Active");
const QString profileIface = nm + QStringLiteral(".Settings.Connection");
const QString wlan = QStringLiteral("802-11-wireless");
const QString securitySetting = wlan + QStringLiteral("-security");

QStringList paths(const QVariant &value)
{
    QStringList result;
    for (const auto &path : qdbus_cast<QList<QDBusObjectPath>>(value))
        result.append(path.path());
    return result;
}

QString pathOf(const QVariant &value) { return value.value<QDBusObjectPath>().path(); }
QVariant pathArg(const QString &path) { return QVariant::fromValue(QDBusObjectPath(path)); }

QString operationError(const QDBusMessage &reply)
{
    const auto name = reply.errorName();
    if (name.contains(u"Permission") || name.contains(u"Denied") || name.contains(u"NotAuthorized"))
        return QObject::tr("Permission to change this Wi-Fi connection was denied.");
    if (name.contains(u"Unknown") || name.contains(u"NotActive"))
        return QObject::tr("The adapter or network is no longer available.");
    if (name.contains(u"Invalid") || name.contains(u"Secret"))
        return QObject::tr("Check the Wi-Fi credentials and try again.");
    if (name.contains(u"NotAllowed"))
        return QObject::tr("The adapter is not ready. Try again shortly.");
    return QObject::tr("NetworkManager could not complete the request.");
}

QString stateLabel(uint state)
{
    switch (state) {
    case 10: return QObject::tr("Unmanaged");
    case 20: return QObject::tr("Unavailable");
    case 30: return QObject::tr("Disconnected");
    case 40: case 50: return QObject::tr("Connecting");
    case 60: return QObject::tr("Authenticating");
    case 70: return QObject::tr("Obtaining an address");
    case 80: case 90: return QObject::tr("Checking connection");
    case 100: return QObject::tr("Connected");
    case 110: return QObject::tr("Disconnecting");
    case 120: return QObject::tr("Connection failed");
    default: return QObject::tr("Unknown");
    }
}

struct Security { QString type; QString keyManagement; };

Security security(const QVariantMap &ap)
{
    // NM80211ApSecurityFlags are part of NetworkManager's public D-Bus ABI.
    const uint flags = ap.value("WpaFlags").toUInt() | ap.value("RsnFlags").toUInt();
    if (flags & 0x400) return {"personal", "sae"};
    if (flags & 0x100) return {"personal", "wpa-psk"};
    if (flags & (0x200 | 0x2000)) return {"enterprise", "wpa-eap"};
    if (flags & (0x800 | 0x1000)) return {"open", "owe"};
    if (!flags && !(ap.value("Flags").toUInt() & 1)) return {"open", {}};
    return {"unsupported", {}};
}

void abandonActivation(const QDBusConnection &bus, const QString &owner, const QString &activation)
{
    if (activation.isEmpty() || activation == u"/") return;
    auto call = QDBusMessage::createMethodCall(owner, managerPath, nm, "DeactivateConnection");
    call.setAutoStartService(false);
    call << QDBusObjectPath(activation);
    bus.send(call);
}

} // namespace

NmWifiBackend::NmWifiBackend(const QDBusConnection &bus, QObject *parent)
    : WifiBackend(parent), bus_(bus)
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        if (action_ == Action::Join && !cancelling_) {
            cancelling_ = true;
            if (!activation_.isEmpty()) stopActivation();
        } else {
            finish({}, tr("The network request timed out."));
        }
    });
    auto *watch = new QDBusServiceWatcher(nm, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watch, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { setOwner(owner); });
    if (auto *iface = bus_.interface()) {
        const auto reply = iface->serviceOwner(nm);
        if (reply.isValid() || reply.error().name() == u"org.freedesktop.DBus.Error.NameHasNoOwner")
            setOwner(reply.value());
    }
}

NmWifiBackend::~NmWifiBackend()
{
    if (action_ == Action::Join && !cancelling_) abandonActivation(bus_, owner_, activation_);
}

void NmWifiBackend::setOwner(const QString &owner)
{
    const auto subscription = [this](const QString &sender, bool connect) {
        for (const auto &interface : {objectManager, properties, profileIface, activeIface}) {
            if (connect) bus_.connect(sender, {}, interface, {}, this, SLOT(networkEvent(QDBusMessage)));
            else bus_.disconnect(sender, {}, interface, {}, this, SLOT(networkEvent(QDBusMessage)));
        }
    };
    if (!owner_.isEmpty()) subscription(owner_, false);
    const bool wasBusy = busy;
    owner_ = owner;
    loading_ = false;
    objects_.clear();
    profiles_.clear();
    profileRequests_.clear();
    pendingEvents_.clear();
    claimedInterfaces.clear();
    ownershipKnown = owner.isEmpty();
    finish({}, wasBusy ? tr("NetworkManager restarted during the request.") : QString{});
    rebuild();
    if (owner_.isEmpty()) return;
    // Subscribe first so signals sent during the initial inventory can be replayed in order.
    subscription(owner_, true);
    discover();
}

void NmWifiBackend::call(const QString &path, const QString &interface, const QString &method,
                         const QVariantList &arguments, ReplyHandler callback, bool interactive, bool activationRequest)
{
    auto msg = QDBusMessage::createMethodCall(owner_, path, interface, method);
    msg.setAutoStartService(false);
    msg.setInteractiveAuthorizationAllowed(interactive);
    msg.setArguments(arguments);
    // When a chooser closes before NM replies, only that reply identifies the activation
    // the chooser started. Keep its watcher alive to cancel that exact connection.
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(msg, interactive ? 120000 : 5000),
                                              activationRequest ? nullptr : this);
    connect(watch, &QDBusPendingCallWatcher::finished, watch,
            [self = QPointer(this), watch, owner = owner_, bus = bus_, serial = operation_,
             activationRequest, callback = std::move(callback)] {
        const auto reply = watch->reply();
        watch->deleteLater();
        if (activationRequest && (!self || self->owner_ != owner || self->operation_ != serial)) {
            if (reply.type() == QDBusMessage::ReplyMessage && reply.signature() == u"o")
                abandonActivation(bus, owner, pathOf(reply.arguments()[0]));
            else if (reply.type() == QDBusMessage::ReplyMessage && reply.signature() == u"ooa{sv}")
                abandonActivation(bus, owner, pathOf(reply.arguments()[1]));
            return;
        }
        if (self && owner == self->owner_) callback(reply);
    });
}

void NmWifiBackend::discover()
{
    if (owner_.isEmpty() || loading_) return;
    loading_ = true;
    pendingEvents_.clear();
    call(basePath, objectManager, "GetManagedObjects", {}, [this](const QDBusMessage &reply) {
        loading_ = false;
        if (reply.signature() != u"a{oa{sa{sv}}}" || reply.type() != QDBusMessage::ReplyMessage) {
            ownershipKnown = false;
            objects_.clear();
            pendingEvents_.clear();
            rebuild();
            if (busy) finish({}, tr("NetworkManager's wireless inventory is unavailable."));
            QTimer::singleShot(3000, this, [this, owner = owner_] { if (owner == owner_ && !ownershipKnown) discover(); });
            return;
        }
        objects_ = qdbus_cast<Objects>(reply.arguments().constFirst());
        ownershipKnown = objects_.contains(QDBusObjectPath(managerPath));
        const auto events = std::exchange(pendingEvents_, {});
        for (const auto &message : events) applyEvent(message);
        rebuild();
    });
}

QVariantMap NmWifiBackend::props(const QString &path, const QString &interface) const
{
    if (path.isEmpty()) return {};
    const auto object = objects_.constFind(QDBusObjectPath(path));
    return object == objects_.cend() ? QVariantMap{} : object->value(interface);
}

void NmWifiBackend::networkEvent(const QDBusMessage &message)
{
    if (message.service() != owner_) return;
    const auto iface = message.interface();
    if (iface != objectManager && iface != properties && iface != profileIface && iface != activeIface) return;
    if (iface == properties && message.signature() == u"sa{sv}as") {
        const auto changedInterface = message.arguments()[0].toString();
        if (changedInterface != nm && changedInterface != deviceIface && changedInterface != wireless
            && changedInterface != apIface && changedInterface != activeIface) return;
    }
    if (loading_) { pendingEvents_.append(message); return; }
    applyEvent(message);
    rebuild();
}

void NmWifiBackend::applyEvent(const QDBusMessage &message)
{
    const auto args = message.arguments();
    const auto member = message.member();
    if (message.interface() == objectManager && member == u"InterfacesAdded" && message.signature() == u"oa{sa{sv}}") {
        auto &object = objects_[args[0].value<QDBusObjectPath>()];
        object.insert(qdbus_cast<Interfaces>(args[1]));
    } else if (message.interface() == objectManager && member == u"InterfacesRemoved" && message.signature() == u"oas") {
        const auto path = args[0].value<QDBusObjectPath>();
        auto it = objects_.find(path);
        if (it == objects_.end()) return;
        for (const auto &iface : args[1].toStringList()) {
            it->remove(iface);
            if (iface == profileIface) retireProfile(path.path());
            if (iface == activeIface && path.path() == activation_ && action_ == Action::Join)
                finish({}, cancelling_ ? QString{} : tr("The Wi-Fi connection ended before it was ready."));
        }
        if (it->isEmpty()) objects_.erase(it);
    } else if (message.interface() == properties && member == u"PropertiesChanged" && message.signature() == u"sa{sv}as") {
        const auto iface = args[0].toString();
        if (iface != nm && iface != deviceIface && iface != wireless && iface != apIface && iface != activeIface) return;
        auto &values = objects_[QDBusObjectPath(message.path())][iface];
        values.insert(qdbus_cast<QVariantMap>(args[1]));
        for (const auto &key : args[2].toStringList()) values.remove(key);
        if (!args[2].toStringList().isEmpty())
            QTimer::singleShot(0, this, &NmWifiBackend::discover);
    } else if (message.interface() == profileIface && member == u"Updated") {
        retireProfile(message.path());
    } else if (message.interface() == activeIface && member == u"StateChanged" && message.signature() == u"uu"
               && action_ == Action::Join && message.path() == activation_ && args[0].toUInt() == 4) {
        const uint reason = args[1].toUInt();
        const auto problem = reason == 9 || reason == 10 ? tr("Authentication failed. Check the Wi-Fi password and retry.")
            : reason == 5 ? tr("The network did not provide a usable address.") : tr("Could not join the Wi-Fi network.");
        finish({}, cancelling_ ? QString{} : problem);
    }
}

void NmWifiBackend::retireProfile(const QString &path)
{
    profiles_.remove(path);
    profileRequests_.remove(path);
}

void NmWifiBackend::loadProfile(const QString &path)
{
    if (profiles_.contains(path) || profileRequests_.contains(path)) return;
    const auto serial = ++sequence_;
    profileRequests_.insert(path, serial);
    call(path, profileIface, "GetSettings", {}, [this, path, serial](const QDBusMessage &reply) {
        if (profileRequests_.value(path) != serial) return;
        profileRequests_.remove(path);
        const bool valid = reply.type() == QDBusMessage::ReplyMessage && reply.signature() == u"a{sa{sv}}";
        profiles_.insert(path, valid ? qdbus_cast<Interfaces>(reply.arguments().constFirst()) : Interfaces{});
        rebuild();
    });
}

QStringList NmWifiBackend::availableProfiles(const QString &adapter) const
{
    return paths(props(adapter, deviceIface).value("AvailableConnections"));
}

QString NmWifiBackend::matchingProfile(const Candidate &c, const QStringList &available) const
{
    for (const auto &path : available) {
        const auto profile = profiles_.value(path);
        const auto wifi = profile.value(wlan);
        if (wifi.value("ssid").toByteArray() != c.ssid) continue;
        const QString mode = wifi.value("mode").toString();
        if (!mode.isEmpty() && mode != u"infrastructure") continue;
        const QByteArray bssid = wifi.value("bssid").toByteArray();
        if (!bssid.isEmpty() && bssid.toHex(':').compare(props(c.ap, apIface).value("HwAddress").toByteArray(), Qt::CaseInsensitive) != 0) continue;
        const auto sec = profile.value(securitySetting);
        const auto key = sec.value("key-mgmt").toString();
        if (key == c.keyManagement || (key == u"wpa-psk" && c.keyManagement == u"sae"
                                      && ((props(c.ap, apIface).value("RsnFlags").toUInt()
                                           | props(c.ap, apIface).value("WpaFlags").toUInt()) & 0x100)))
            return path;
    }
    return {};
}

void NmWifiBackend::rebuild()
{
    adapters.clear();
    networks.clear();
    claimedInterfaces.clear();
    candidates_.clear();
    const auto global = props(managerPath, nm);
    bool claimsReady = !owner_.isEmpty() && global.contains("Devices");
    for (const auto &adapter : paths(global.value("Devices"))) {
        const auto dev = props(adapter, deviceIface);
        if (!dev.contains("DeviceType")) { claimsReady = false; continue; }
        if (dev.value("DeviceType").toUInt() != 2) continue;
        const auto iface = dev.value("Interface").toString();
        if (!dev.contains("Managed") || iface.isEmpty()) { claimsReady = false; continue; }
        if (!dev.value("Managed").toBool()) continue;
        claimedInterfaces << iface;
        const auto wifi = props(adapter, wireless);
        const uint state = dev.value("State").toUInt();
        QString stateText = stateLabel(state);
        if (global.contains("WirelessHardwareEnabled") && !global.value("WirelessHardwareEnabled").toBool())
            stateText = tr("Wi-Fi is hardware blocked");
        else if (global.contains("WirelessEnabled") && !global.value("WirelessEnabled").toBool())
            stateText = tr("Wi-Fi is turned off");
        adapters.append(QVariantMap{{"id", adapter}, {"name", iface}, {"connected", state == 100}, {"state", stateText}});
        const auto activeAp = pathOf(wifi.value("ActiveAccessPoint"));
        const auto available = availableProfiles(adapter);
        for (const auto &profile : available) loadProfile(profile);
        for (const auto &apPath : paths(wifi.value("AccessPoints"))) {
            const auto ap = props(apPath, apIface);
            const auto ssid = ap.value("Ssid").toByteArray();
            if (ssid.isEmpty() || ssid.size() > 32 || !ap.contains("Flags") || !ap.contains("RsnFlags")
                || !ap.contains("WpaFlags") || ap.value("Mode").toUInt() != 2) continue;
            Candidate c;
            c.ap = apPath;
            c.ssid = ssid;
            const auto sec = security(ap);
            c.security = sec.type;
            c.keyManagement = sec.keyManagement;
            c.strength = ap.value("Strength", -1).toInt();
            c.connected = apPath == activeAp && state == 100;
            c.profile = matchingProfile(c, available);
            const QString id = QString::fromLatin1(ssid.toHex()) + u':' + sec.type + u':' + sec.keyManagement;
            auto key = qMakePair(adapter, id);
            const auto existing = candidates_.constFind(key);
            if (existing == candidates_.cend() || c.connected
                || (!existing->connected && (c.profile.isEmpty() == existing->profile.isEmpty()
                     ? c.strength > existing->strength : !c.profile.isEmpty())))
                candidates_.insert(key, c);
        }
    }
    if (!owner_.isEmpty()) ownershipKnown = claimsReady;
    for (auto it = candidates_.cbegin(); it != candidates_.cend(); ++it) {
        networks.append(QVariantMap{{"id", it.key().second}, {"adapter", it.key().first}, {"name", networkDisplayName(QString::fromUtf8(it->ssid))},
            {"security", it->security}, {"saved", !it->profile.isEmpty()}, {"connected", it->connected}, {"strength", it->strength}});
    }
    updateProgress();
    emit changed();
}

bool NmWifiBackend::begin(Action action, const QString &adapter, const QString &progress)
{
    if (busy) return false;
    const auto device = props(adapter, deviceIface);
    if (!ownershipKnown || !device.value("Managed").toBool() || device.value("DeviceType").toUInt() != 2
        || !claimedInterfaces.contains(device.value("Interface").toString())) {
        finish({}, tr("This adapter is no longer managed by NetworkManager."));
        return false;
    }
    action_ = action;
    target_ = adapter;
    busy = true;
    status = progress;
    error.clear();
    ++operation_;
    deadline_.start(action == Action::Scan ? 30000 : 125000);
    emit changed();
    return true;
}

void NmWifiBackend::finish(const QString &progress, const QString &problem)
{
    ++operation_;
    deadline_.stop();
    busy = false;
    requestAccepted_ = false;
    cancelling_ = false;
    target_.clear();
    activation_.clear();
    newProfile_.clear();
    action_ = Action::Idle;
    status = progress;
    error = problem;
    emit changed();
}

void NmWifiBackend::scan(const QString &adapter)
{
    if (!begin(Action::Scan, adapter, tr("Scanning for Wi-Fi…"))) return;
    previousScan_ = props(adapter, wireless).value("LastScan", -1).toLongLong();
    call(adapter, wireless, "RequestScan", {QVariantMap{}}, [this, serial = operation_](const QDBusMessage &reply) {
        if (serial != operation_) return;
        if (reply.type() == QDBusMessage::ErrorMessage) { finish({}, operationError(reply)); return; }
        requestAccepted_ = true;
        updateProgress();
    }, true);
}

void NmWifiBackend::join(const QString &adapter, const QString &network, const QString &password)
{
    if (busy) return;
    const auto it = candidates_.constFind(qMakePair(adapter, network));
    if (it == candidates_.cend()) { finish({}, tr("This network is no longer available.")); return; }
    const auto candidate = it.value();
    const auto available = availableProfiles(adapter);
    for (const auto &profile : available) {
        if (profileRequests_.contains(profile)) { finish({}, tr("Saved networks are loading. Try again shortly.")); return; }
    }
    if (candidate.security == u"unsupported" || (candidate.security == u"enterprise" && candidate.profile.isEmpty())) {
        finish({}, tr("This network requires a configured profile.")); return;
    }
    if (candidate.security == u"personal" && candidate.profile.isEmpty() && password.isEmpty()) {
        finish({}, tr("A password is required for this network.")); return;
    }
    if (!begin(Action::Join, adapter, tr("Connecting to %1…").arg(networkDisplayName(QString::fromUtf8(candidate.ssid))))) return;
    const bool create = candidate.profile.isEmpty();
    QVariantList args;
    if (create) {
        // Scope new profiles to the initiating local user. NetworkManager owns the stored credential.
        const auto *account = getpwuid(getuid());
        if (!account || !account->pw_name) { finish({}, tr("Could not identify the local user.")); return; }
        Interfaces settings;
        settings["connection"] = {{"type", wlan}, {"id", networkDisplayName(QString::fromUtf8(candidate.ssid))},
            {"permissions", QStringList{QStringLiteral("user:%1:").arg(QString::fromLocal8Bit(account->pw_name))}}};
        settings[wlan] = {{"ssid", candidate.ssid}, {"mode", "infrastructure"}};
        if (!candidate.keyManagement.isEmpty()) {
            settings[securitySetting].insert("key-mgmt", candidate.keyManagement);
            if (candidate.security == u"personal") settings[securitySetting].insert("psk", password);
        }
        args << QVariant::fromValue(settings) << pathArg(adapter) << pathArg(candidate.ap)
             << QVariantMap{{"persist", "volatile"}};
    } else {
        args << pathArg(candidate.profile) << pathArg(adapter) << pathArg(candidate.ap);
    }
    call(managerPath, nm, create ? "AddAndActivateConnection2" : "ActivateConnection", args,
         [this, create, serial = operation_](const QDBusMessage &reply) {
        if (serial != operation_) return;
        if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != (create ? u"ooa{sv}" : u"o")) {
            finish({}, cancelling_ ? QString{} : operationError(reply));
            return;
        }
        activation_ = pathOf(reply.arguments()[create ? 1 : 0]);
        if (create) newProfile_ = pathOf(reply.arguments()[0]);
        requestAccepted_ = true;
        if (cancelling_) stopActivation(); else updateProgress();
    }, true, true);
}

void NmWifiBackend::disconnectWifi(const QString &adapter)
{
    if (!begin(Action::Disconnect, adapter, tr("Disconnecting…"))) return;
    call(adapter, deviceIface, "Disconnect", {}, [this, serial = operation_](const QDBusMessage &reply) {
        if (serial != operation_) return;
        if (reply.type() == QDBusMessage::ErrorMessage) { finish({}, operationError(reply)); return; }
        requestAccepted_ = true;
        updateProgress();
    }, true);
}

void NmWifiBackend::updateProgress()
{
    if (!busy) return;
    const auto device = props(target_, deviceIface);
    if (!device.value("Managed").toBool() || device.value("DeviceType").toUInt() != 2) {
        finish({}, tr("The wireless adapter is no longer available.")); return;
    }
    if (!requestAccepted_ || cancelling_) return;
    const uint state = device.value("State").toUInt();
    if (action_ == Action::Scan) {
        if (props(target_, wireless).value("LastScan", -1).toLongLong() != previousScan_) finish(tr("Scan complete"));
    } else if (action_ == Action::Disconnect) {
        if (state <= 30) finish(tr("Disconnected"));
    } else if (action_ == Action::Join) {
        const auto active = props(activation_, activeIface);
        if (active.value("State").toUInt() == 4) {
            finish({}, tr("Could not join the Wi-Fi network. Check the credentials and retry."));
        } else if (active.value("State").toUInt() == 2) {
            if (newProfile_.isEmpty()) { finish(tr("Connected")); return; }
            action_ = Action::Save;
            status = tr("Saving the connected network…");
            // Commit only after association and IP configuration succeed. NetworkManager
            // removes the volatile profile (including incorrect credentials) on failure.
            call(newProfile_, profileIface, "Update2",
                 {QVariant::fromValue(Interfaces{}), uint(1), QVariantMap{}},
                 [this, serial = operation_](const QDBusMessage &reply) {
                if (serial == operation_) finish(tr("Connected"), reply.type() == QDBusMessage::ErrorMessage
                    ? tr("Connected for this session, but NetworkManager could not save the profile.") : QString{});
            }, true);
        } else if (pathOf(device.value("ActiveConnection")) == activation_) {
            status = stateLabel(state);
        }
    }
}

void NmWifiBackend::stopActivation()
{
    call(managerPath, nm, "DeactivateConnection", {pathArg(activation_)},
         [this, serial = operation_](const QDBusMessage &reply) {
        if (serial == operation_) finish({}, reply.type() == QDBusMessage::ErrorMessage ? operationError(reply) : QString{});
    }, true);
}

void NmWifiBackend::cancel()
{
    if (action_ == Action::Join && !cancelling_) {
        cancelling_ = true;
        status = tr("Cancelling…");
        emit changed();
        if (!activation_.isEmpty()) stopActivation();
    } else if (action_ == Action::Scan) {
        // NetworkManager has no scan cancellation. The radio completes that scan normally.
        finish({});
    }
}

} // namespace HyprShelld
