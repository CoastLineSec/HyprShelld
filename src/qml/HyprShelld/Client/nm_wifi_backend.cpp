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
const QString ethernet = deviceIface + QStringLiteral(".Wired");
const QString lan = QStringLiteral("802-3-ethernet");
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
        return QObject::tr("Permission to change the network configuration was denied.");
    if (name.contains(u"VersionIdMismatch"))
        return QObject::tr("This saved network changed. Review the updated settings and try again.");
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
    if (flags & 0x200) return {"enterprise", "wpa-eap"};
    if (flags & 0x2000) return {"provisioned", "wpa-eap-suite-b-192"};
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
        if ((action_ == Action::Join || action_ == Action::WiredJoin) && !cancelling_) {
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
    if ((action_ == Action::Join || action_ == Action::WiredJoin) && !cancelling_) abandonActivation(bus_, owner_, activation_);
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
            && changedInterface != apIface && changedInterface != activeIface && changedInterface != ethernet && changedInterface != profileIface) return;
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
            if (iface == activeIface && path.path() == activation_ && (action_ == Action::Join || action_ == Action::WiredJoin))
                finish({}, cancelling_ ? QString{} : tr("The connection ended before it was ready."));
        }
        if (it->isEmpty()) objects_.erase(it);
    } else if (message.interface() == properties && member == u"PropertiesChanged" && message.signature() == u"sa{sv}as") {
        const auto iface = args[0].toString();
        if (iface != nm && iface != deviceIface && iface != wireless && iface != apIface && iface != activeIface && iface != ethernet && iface != profileIface) return;
        auto &values = objects_[QDBusObjectPath(message.path())][iface];
        values.insert(qdbus_cast<QVariantMap>(args[1]));
        for (const auto &key : args[2].toStringList()) values.remove(key);
        if (!args[2].toStringList().isEmpty())
            QTimer::singleShot(0, this, &NmWifiBackend::discover);
    } else if (message.interface() == profileIface && member == u"Updated") {
        retireProfile(message.path());
    } else if (message.interface() == activeIface && member == u"StateChanged" && message.signature() == u"uu"
               && (action_ == Action::Join || action_ == Action::WiredJoin) && message.path() == activation_ && args[0].toUInt() == 4) {
        const uint reason = args[1].toUInt();
        const auto problem = reason == 9 || reason == 10 ? tr("Authentication failed. Check the Wi-Fi password and retry.")
            : reason == 5 ? tr("The network did not provide a usable address.") : tr("The connection could not be established.");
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
        Interfaces summary;
        if (valid) {
            const auto settings = qdbus_cast<Interfaces>(reply.arguments().first());
            if (settings.contains(wlan)) {
                const auto connection = settings.value("connection");
                const auto wifi = settings.value(wlan);
                for (const auto &key : {"uuid", "type", "id", "interface-name", "autoconnect"})
                    if (connection.contains(key)) summary["connection"].insert(key, connection.value(key));
                for (const auto &key : {"ssid", "mode", "bssid", "hidden"})
                    if (wifi.contains(key)) summary[wlan].insert(key, wifi.value(key));
                summary[securitySetting].insert("key-mgmt", settings.value(securitySetting).value("key-mgmt"));
            }
        }
        profiles_.insert(path, summary);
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
    radios.clear();
    wired.clear();
    candidates_.clear();
    bool hasManagedWifi = false;
    bool hasOtherWifi = false;
    const auto global = props(managerPath, nm);
    bool claimsReady = !owner_.isEmpty() && global.contains("Devices");
    for (const auto &adapter : paths(global.value("Devices"))) {
        const auto dev = props(adapter, deviceIface);
        if (!dev.contains("DeviceType")) { claimsReady = false; continue; }
        const auto type = dev.value("DeviceType").toUInt();
        if (type != 2 && type != 1) continue;
        const auto iface = dev.value("Interface").toString();
        if (!dev.contains("Managed") || iface.isEmpty()) { claimsReady = false; continue; }
        if (!dev.value("Managed").toBool()) {
            hasOtherWifi |= type == 2;
            continue;
        }
        claimedInterfaces << iface;
        if (type == 1) {
            const uint state = dev.value("State").toUInt();
            const bool carrier = props(adapter, ethernet).value("Carrier").toBool();
            wired.append(QVariantMap{{"id", adapter}, {"name", iface}, {"connected", state == 100},
                {"canConnect", carrier && state == 30}, {"canDisconnect", state >= 40 && state <= 100}, {"state", carrier ? stateLabel(state) : tr("Cable unplugged")}});
            continue;
        }
        hasManagedWifi = true;
        const auto wifi = props(adapter, wireless);
        const uint state = dev.value("State").toUInt();
        QString stateText = stateLabel(state);
        if (global.contains("WirelessHardwareEnabled") && !global.value("WirelessHardwareEnabled").toBool())
            stateText = tr("Wi-Fi is hardware blocked");
        else if (global.contains("WirelessEnabled") && !global.value("WirelessEnabled").toBool())
            stateText = tr("Wi-Fi is turned off");
        const bool powered = global.value("WirelessEnabled", true).toBool()
            && global.value("WirelessHardwareEnabled", true).toBool();
        adapters.append(QVariantMap{{"id", adapter}, {"name", iface}, {"connected", state == 100},
            {"powered", powered}, {"canScan", powered && state >= 30 && state <= 100}, {"state", stateText}});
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
    if (hasManagedWifi && global.contains("WirelessEnabled")) {
        const bool hardware = global.value("WirelessHardwareEnabled", true).toBool();
        radios.append(QVariantMap{{"id", managerPath}, {"name", tr("Wi-Fi (all radios)")},
            {"enabled", global.value("WirelessEnabled").toBool()}, {"canToggle", hardware && !hasOtherWifi && ownershipKnown},
            {"state", !hardware ? tr("Hardware blocked") : hasOtherWifi ? tr("NetworkManager does not manage every Wi-Fi adapter") : QString{}}});
    }
    publishProfiles();
    for (auto it = candidates_.cbegin(); it != candidates_.cend(); ++it) {
        networks.append(QVariantMap{{"id", it.key().second}, {"adapter", it.key().first}, {"name", networkDisplayName(QString::fromUtf8(it->ssid))},
            {"security", it->security}, {"saved", !it->profile.isEmpty()}, {"connected", it->connected}, {"strength", it->strength}});
    }
    updateProgress();
    emit changed();
}

void NmWifiBackend::publishProfiles()
{
    savedNetworks.clear();
    savedPaths_.clear();
    QSet<QString> activeProfiles;
    for (auto item = objects_.cbegin(); item != objects_.cend(); ++item) {
        const auto active = item->value(activeIface);
        if (active.value("State").toUInt() == 2)
            activeProfiles.insert(pathOf(active.value("Connection")));
    }
    for (auto item = objects_.cbegin(); item != objects_.cend(); ++item) {
        if (!item->contains(profileIface)) continue;
        const auto properties = item->value(profileIface);
        // Volatile, unsaved and external profiles are runtime state.
        if (properties.value("Unsaved").toBool() || (properties.value("Flags").toUInt() & (1u | 4u | 8u))) continue;
        const auto path = item.key().path();
        loadProfile(path);
        const auto profile = profiles_.value(path);
        const auto connection = profile.value("connection");
        const auto id = connection.value("uuid").toString();
        const auto mode = profile.value(wlan).value("mode").toString();
        if (id.isEmpty() || connection.value("type") != wlan || (!mode.isEmpty() && mode != u"infrastructure")) continue;
        savedPaths_.insert(id, path);
        savedNetworks.append(QVariantMap{{"id", id},
            {"name", networkDisplayName(connection.value("id").toString())},
            {"interfaceName", connection.value("interface-name").toString()},
            {"autoConnect", connection.value("autoconnect", true).toBool()}, {"connected", activeProfiles.contains(path)}});
    }
}

void NmWifiBackend::setRadioEnabled(const QString &id, bool value)
{
    if (busy) return;
    if (id != managerPath || radios.isEmpty() || !radios.first().toMap().value("canToggle").toBool()) {
        finish({}, tr("The wireless radio is unavailable or managed elsewhere."));
        return;
    }
    if (radios.first().toMap().value("enabled").toBool() == value) { finish({}); return; }
    if (!begin(Action::Radio, id, tr("Changing Wi-Fi power…"))) return;
    requestedPower_ = value;
    call(managerPath, properties, "Set", {nm, "WirelessEnabled", QVariant::fromValue(QDBusVariant(value))},
         [this, serial = operation_](const QDBusMessage &reply) {
        if (serial != operation_) return;
        if (reply.type() == QDBusMessage::ErrorMessage) { finish({}, operationError(reply)); return; }
        requestAccepted_ = true;
        updateProgress();
    }, true);
}

void NmWifiBackend::setWiredConnected(const QString &adapter, bool value)
{
    if (!begin(value ? Action::WiredJoin : Action::WiredDisconnect, adapter,
               value ? tr("Connecting Ethernet…") : tr("Disconnecting Ethernet…"))) return;
    const auto state = props(adapter, deviceIface).value("State").toUInt();
    if ((value && state == 100) || (!value && state <= 30)) { finish({}); return; }
    if (!value) {
        requestDisconnect(adapter);
        return;
    }
    if (!props(adapter, ethernet).value("Carrier").toBool()) {
        finish({}, tr("Connect an Ethernet cable and try again."));
        return;
    }
    if (!availableProfiles(adapter).isEmpty()) {
        // NM chooses the best compatible profile and keeps all of its original settings.
        activate(adapter, "/", "/");
        return;
    }
    // An adapter with no profile can still be brought up with automatic addressing.
    const auto *account = getpwuid(getuid());
    if (!account || !account->pw_name) { finish({}, tr("Could not identify the local user.")); return; }
    const auto name = props(adapter, deviceIface).value("Interface").toString();
    const Interfaces settings{{"connection", {{"type", lan}, {"id", tr("Ethernet %1").arg(name)},
        {"interface-name", name}, {"permissions", QStringList{QStringLiteral("user:%1:").arg(QString::fromLocal8Bit(account->pw_name))}}}},
        {lan, {}}};
    activate(adapter, {}, "/", settings);
}

void NmWifiBackend::joinHidden(const QString &adapter, const QString &ssid, const QString &type, const QString &password)
{
    if (busy) return;
    Candidate candidate;
    candidate.ssid = ssid.toUtf8();
    candidate.security = type;
    candidate.ap = QStringLiteral("/");
    if (candidate.ssid.isEmpty() || candidate.ssid.size() > 32 || (type != u"open" && type != u"personal")) {
        finish({}, tr("Enter a network name and choose its security."));
        return;
    }
    const auto name = props(adapter, deviceIface).value("Interface").toString();
    if (!profileRequests_.isEmpty()) {
        finish({}, tr("Saved networks are loading. Try again shortly."));
        return;
    }
    for (const auto &path : std::as_const(savedPaths_)) {
        const auto profile = profiles_.value(path);
        const auto wifi = profile.value(wlan);
        const auto device = profile.value("connection").value("interface-name").toString();
        const auto key = profile.value(securitySetting).value("key-mgmt").toString();
        if (wifi.value("ssid").toByteArray() == candidate.ssid && wifi.value("hidden").toBool()
            && (device.isEmpty() || device == name)
            && (type == u"open" ? key.isEmpty() || key == u"owe" : key == u"wpa-psk" || key == u"sae")) {
            candidate.profile = path;
            break;
        }
    }
    if (type == u"personal") {
        if (candidate.profile.isEmpty() && password.isEmpty()) {
            finish({}, tr("A password is required for this network."));
            return;
        }
        candidate.keyManagement = QStringLiteral("wpa-psk");
    }
    activateWifi(adapter, candidate, password);
}

void NmWifiBackend::setAutoConnect(const QString &id, bool enabled) { updateProfile(id, false, enabled); }
void NmWifiBackend::forgetNetwork(const QString &id) { updateProfile(id, true, false); }

void NmWifiBackend::updateProfile(const QString &id, bool forget, bool enabled)
{
    if (busy) return;
    const auto path = savedPaths_.value(id);
    if (path.isEmpty()) { finish({}, tr("This saved network is no longer available.")); return; }
    if (!begin(Action::Profile, id, forget ? tr("Forgetting saved network…") : tr("Saving auto-connect preference…"))) return;
    const auto done = [this, serial = operation_, path](const QDBusMessage &reply) {
        if (serial != operation_) return;
        retireProfile(path);
        finish({}, reply.type() == QDBusMessage::ErrorMessage ? operationError(reply) : QString{});
        discover();
    };
    if (forget) {
        call(path, profileIface, "Delete", {}, done, true);
        return;
    }
    // Read the revision before the snapshot. Update2 rejects the edit if any setting,
    // including a field beyond the shell's UI, changes before the write.
    call(path, properties, "Get", {profileIface, "VersionId"},
         [this, id, path, enabled, done, serial = operation_](const QDBusMessage &versionReply) {
        if (serial != operation_) return;
        const auto version = versionReply.arguments().value(0).value<QDBusVariant>().variant().toULongLong();
        if (versionReply.type() != QDBusMessage::ReplyMessage || !version) {
            finish({}, tr("NetworkManager could not confirm the version of this saved network."));
            return;
        }
        call(path, profileIface, "GetSettings", {}, [this, id, path, version, enabled, done, serial](const QDBusMessage &reply) {
            if (serial != operation_) return;
            if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != u"a{sa{sv}}") {
                finish({}, operationError(reply)); return;
            }
            auto settings = qdbus_cast<Interfaces>(reply.arguments().first());
            if (settings.value("connection").value("uuid") != id || savedPaths_.value(id) != path) {
                finish({}, tr("The selected profile changed. Review the saved network and try again."));
                return;
            }
            if (settings.value("connection").value("autoconnect", true).toBool() == enabled) {
                done(reply);
                return;
            }
            settings["connection"]["autoconnect"] = enabled;
            // GetSettings omits secrets. NM retains existing secrets on an update containing none.
            call(path, profileIface, "Update2", {QVariant::fromValue(settings), uint(1), QVariantMap{{"version-id",version}}}, done, true);
        });
    });
}

bool NmWifiBackend::begin(Action action, const QString &adapter, const QString &progress)
{
    if (busy) return false;
    const bool usesDevice = action != Action::Profile && action != Action::Radio;
    const auto device = usesDevice ? props(adapter, deviceIface) : QVariantMap{};
    const uint expectedType = action == Action::WiredJoin || action == Action::WiredDisconnect ? 1 : 2;
    if (!ownershipKnown || owner_.isEmpty() || (usesDevice && (!device.value("Managed").toBool()
        || device.value("DeviceType").toUInt() != expectedType
        || !claimedInterfaces.contains(device.value("Interface").toString())))) {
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
    if (candidate.security == u"unsupported" || ((candidate.security == u"enterprise" || candidate.security == u"provisioned") && candidate.profile.isEmpty())) {
        finish({}, tr("This network requires a configured profile.")); return;
    }
    if (candidate.security == u"personal" && candidate.profile.isEmpty() && password.isEmpty()) {
        finish({}, tr("A password is required for this network.")); return;
    }
    activateWifi(adapter, candidate, password);
}

void NmWifiBackend::joinEnterprise(const QString &adapter, const QString &network, const QVariantMap &credentials)
{
    const auto it = candidates_.constFind(qMakePair(adapter, network));
    if (it == candidates_.cend() || it->security != u"enterprise" || !it->profile.isEmpty()
        || credentials.value("ca").toByteArray().isEmpty() || !profileRequests_.isEmpty()) {
        finish({}, tr("The network or its saved profile changed. Select it again.")); return;
    }
    const auto *account = getpwuid(getuid());
    if (!account || !account->pw_name) { finish({}, tr("Could not identify the local user.")); return; }
    if (!begin(Action::Join, adapter, tr("Authenticating to the enterprise network…"))) return;
    const auto method = credentials.value("method").toString();
    Interfaces settings;
    settings["connection"] = {{"type",wlan},{"id",networkDisplayName(QString::fromUtf8(it->ssid))},
        {"permissions",QStringList{QStringLiteral("user:%1:").arg(QString::fromLocal8Bit(account->pw_name))}}};
    settings[wlan] = {{"ssid",it->ssid},{"mode","infrastructure"}};
    settings[securitySetting] = {{"key-mgmt","wpa-eap"}};
    settings["802-1x"] = {{"eap",QStringList{method}},{"phase2-auth",method == u"peap" ? "mschapv2" : "pap"},
        {"anonymous-identity","anonymous"},{"identity",credentials.value("identity")},{"password",credentials.value("password")},
        {"ca-cert",credentials.value("ca")},{"domain-match",credentials.value("server")}};
    activate(adapter, {}, it->ap, settings);
}

void NmWifiBackend::activateWifi(const QString &adapter, const Candidate &candidate, const QString &password)
{
    if (!begin(Action::Join, adapter, tr("Connecting to %1…").arg(networkDisplayName(QString::fromUtf8(candidate.ssid))))) return;
    Interfaces settings;
    if (candidate.profile.isEmpty()) {
        // Scope new profiles to the initiating local user. NetworkManager owns the stored credential.
        const auto *account = getpwuid(getuid());
        if (!account || !account->pw_name) { finish({}, tr("Could not identify the local user.")); return; }
        settings["connection"] = {{"type", wlan}, {"id", networkDisplayName(QString::fromUtf8(candidate.ssid))},
            {"permissions", QStringList{QStringLiteral("user:%1:").arg(QString::fromLocal8Bit(account->pw_name))}}};
        settings[wlan] = {{"ssid", candidate.ssid}, {"mode", "infrastructure"}};
        if (candidate.ap == u"/") settings[wlan].insert("hidden", true);
        if (!candidate.keyManagement.isEmpty()) {
            settings[securitySetting].insert("key-mgmt", candidate.keyManagement);
            if (candidate.security == u"personal") settings[securitySetting].insert("psk", password);
        }
    }
    activate(adapter, candidate.profile, candidate.ap, settings);
}

void NmWifiBackend::activate(const QString &adapter, const QString &profile, const QString &specific, const Interfaces &settings)
{
    const bool create = !settings.isEmpty();
    QVariantList args;
    if (create) {
        args << QVariant::fromValue(settings) << pathArg(adapter) << pathArg(specific)
             << QVariantMap{{"persist", "volatile"}};
    } else {
        args << pathArg(profile) << pathArg(adapter) << pathArg(specific);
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
    requestDisconnect(adapter);
}

void NmWifiBackend::requestDisconnect(const QString &adapter)
{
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
    if (action_ == Action::Profile) return;
    if (action_ == Action::Radio) {
        if (requestAccepted_ && props(managerPath, nm).value("WirelessEnabled").toBool() == requestedPower_)
            finish({});
        return;
    }
    const auto device = props(target_, deviceIface);
    if (!device.value("Managed").toBool()) {
        finish({}, tr("The network adapter is no longer available.")); return;
    }
    if (!requestAccepted_ || cancelling_) return;
    const uint state = device.value("State").toUInt();
    if (action_ == Action::Scan) {
        if (props(target_, wireless).value("LastScan", -1).toLongLong() != previousScan_) finish(tr("Scan complete"));
    } else if (action_ == Action::Disconnect || action_ == Action::WiredDisconnect) {
        if (state <= 30) finish(tr("Disconnected"));
    } else if (action_ == Action::Join || action_ == Action::WiredJoin) {
        const auto active = props(activation_, activeIface);
        if (active.value("State").toUInt() == 4) {
            finish({}, action_ == Action::WiredJoin ? tr("Could not activate the wired connection.")
                                                    : tr("Could not join the Wi-Fi network. Check the credentials and retry."));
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
    if ((action_ == Action::Join || action_ == Action::WiredJoin) && !cancelling_) {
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
