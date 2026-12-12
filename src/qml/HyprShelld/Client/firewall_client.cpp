#include "firewall_client.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QFutureWatcher>
#include <QtConcurrentRun>

namespace HyprShelld {
namespace {
const QString daemon = QStringLiteral("org.fedoraproject.FirewallD1");
const QString root = QStringLiteral("/org/fedoraproject/FirewallD1");
const QString zoneInterface = daemon + QStringLiteral(".zone");
const QString configInterface = daemon + QStringLiteral(".config");
const QString configZoneInterface = configInterface + QStringLiteral(".zone");
const QString config = root + QStringLiteral("/config");
using ZoneBindings = QMap<QString, QStringList>;
using ActiveZones = QMap<QString, ZoneBindings>;

QDBusMessage call(const QDBusConnection &bus, const QString &owner, const QString &path,
                  const QString &interface, const QString &method, const QVariantList &arguments = {},
                  bool interactive = false)
{
    auto request = QDBusMessage::createMethodCall(owner, path, interface, method);
    request.setArguments(arguments);
    request.setAutoStartService(false);
    request.setInteractiveAuthorizationAllowed(interactive);
    return bus.call(request, QDBus::Block, interactive ? 120000 : 5000);
}

QString failure(const QDBusMessage &reply)
{
    if (reply.type() == QDBusMessage::ErrorMessage)
        return reply.errorMessage().isEmpty() ? reply.errorName() : reply.errorMessage();
    return FirewallClient::tr("The firewall returned an unexpected response.");
}

// Firewalld versions can ask polkit for interactive authorization even when a
// caller sent a noninteractive message. Check on our own bus identity before
// inspecting protected data. Browsing must never initiate an unlock.
bool authorized(const QDBusConnection &bus, const QString &action, bool interactive, QString &error)
{
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name") << QVariantMap{{"name", bus.baseService()}};
    subject.endStructure();
    auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"),
        QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
        QStringLiteral("org.freedesktop.PolicyKit1.Authority"), QStringLiteral("CheckAuthorization"));
    request.setInteractiveAuthorizationAllowed(interactive);
    request.setArguments({QVariant::fromValue(subject), daemon + action,
                          QVariant::fromValue(QMap<QString, QString>{}), uint(interactive), QString()});
    const auto reply = bus.call(request, QDBus::Block, interactive ? 120000 : 5000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != u"(bba{ss})") {
        error = FirewallClient::tr("Could not check firewall authorization. %1").arg(failure(reply));
        return false;
    }
    const auto result = reply.arguments().front().value<QDBusArgument>();
    bool allowed = false, challenge = false;
    QMap<QString, QString> details;
    result.beginStructure();
    result >> allowed >> challenge >> details;
    result.endStructure();
    return allowed && !challenge;
}

template <typename T>
bool get(const QDBusMessage &message, T &value, QString &error)
{
    const QDBusReply<T> reply(message);
    if (!reply.isValid()) {
        error = failure(message);
        return false;
    }
    value = reply.value();
    return true;
}

QStringList sorted(QStringList names)
{
    names.removeDuplicates();
    names.sort();
    return names;
}
} // namespace

FirewallClient::FirewallClient(QObject *parent)
    : FirewallClient(QDBusConnection::systemBus(), parent)
{}

FirewallClient::FirewallClient(const QDBusConnection &bus, QObject *parent)
    : QObject(parent), bus_(bus)
{
    qDBusRegisterMetaType<QMap<QString, QString>>();
    qDBusRegisterMetaType<ZoneBindings>();
    qDBusRegisterMetaType<ActiveZones>();
    debounce_.setSingleShot(true);
    debounce_.setInterval(120);
    connect(&debounce_, &QTimer::timeout, this, [this] {
        if (busy_) refreshPending_ = true;
        else start({Action::Read, selectedZone()});
    });
    auto *watcher = new QDBusServiceWatcher(daemon, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this] {
        if (!active_) return;
        ++generation_;
        snapshot_ = {};
        snapshot_.state = QStringLiteral("loading");
        error_.clear();
        scheduleRefresh();
        emit changed();
    });
    bus_.connect(daemon, root, QStringLiteral("org.freedesktop.DBus.Properties"),
                 QStringLiteral("PropertiesChanged"), this, SLOT(scheduleRefresh()));
    for (const auto &interface : {daemon, zoneInterface, configInterface, configZoneInterface})
        bus_.connect(daemon, {}, interface, {}, this, SLOT(scheduleRefresh()));
}

void FirewallClient::scheduleRefresh()
{
    if (active_) debounce_.start();
}

void FirewallClient::setActive(bool value)
{
    if (active_ == value) return;
    active_ = value;
    ++generation_;
    debounce_.stop();
    snapshot_ = {};
    error_.clear();
    refreshPending_ = busy_ && active_;
    if (value) {
        snapshot_.state = QStringLiteral("loading");
        if (!busy_) start({Action::Read, {}});
    }
    emit activeChanged();
    emit changed();
}

void FirewallClient::refresh()
{
    if (!active_ || busy_) return;
    error_.clear();
    start({Action::Read, selectedZone()});
}

void FirewallClient::setSelectedZone(const QString &zone)
{
    if (!active_ || busy_ || zone == selectedZone() || !snapshot_.zoneNames.contains(zone)) return;
    error_.clear();
    start({Action::Read, zone});
}

void FirewallClient::unlock()
{
    if (!active_ || busy_ || state() != u"locked") return;
    error_.clear();
    start({Action::Unlock, selectedZone(), {}, false, snapshot_.owner});
}

void FirewallClient::setServiceAllowed(const QString &zone, const QString &service, bool allowed)
{
    if (!active_ || busy_ || state() != u"ready" || zone != selectedZone() || service.isEmpty()) return;
    if (!snapshot_.catalog.contains(service) && !snapshot_.runtime.contains(service)
        && !snapshot_.permanent.contains(service)) return;
    error_.clear();
    start({Action::ChangeService, zone, service, allowed, snapshot_.owner});
}

void FirewallClient::setDefaultZone(const QString &zone)
{
    if (!active_ || busy_ || state() != u"ready" || zone == defaultZone()
        || !snapshot_.zoneNames.contains(zone)) return;
    error_.clear();
    start({Action::ChangeDefault, zone, {}, false, snapshot_.owner, defaultZone()});
}

void FirewallClient::start(Request request)
{
    if (!active_ || busy_) return;
    busy_ = true;
    const auto generation = generation_;
    auto *watcher = new QFutureWatcher<Snapshot>(this);
    connect(watcher, &QFutureWatcher<Snapshot>::finished, this, [this, watcher, generation, request] {
        auto result = watcher->result();
        watcher->deleteLater();
        busy_ = false;
        if (active_ && generation == generation_) {
            if (request.action != Action::Read)
                error_ = result.error;
            snapshot_ = std::move(result);
        }
        if (active_ && refreshPending_) {
            refreshPending_ = false;
            scheduleRefresh();
        }
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run(&FirewallClient::run, bus_, std::move(request)));
    emit changed();
}

FirewallClient::Snapshot FirewallClient::read(const QDBusConnection &bus, const QString &owner, const QString &zone)
{
    Snapshot snapshot;
    snapshot.owner = owner;
    auto canInspect = [&](const QString &action) {
        const bool allowed = authorized(bus, action, false, snapshot.error);
        if (!allowed) snapshot.state = snapshot.error.isEmpty() ? QStringLiteral("locked") : QStringLiteral("error");
        return allowed;
    };
    if (!canInspect(QStringLiteral(".info"))) return snapshot;

    snapshot.state = QStringLiteral("error");
    bool panic = false;
    if (!get(call(bus, owner, root, daemon, "queryPanicMode"), panic, snapshot.error))
        return snapshot;
    if (panic) {
        snapshot.error = tr("Firewalld panic mode is active. Traffic is blocked until an administrator ends panic mode.");
        return snapshot;
    }
    ActiveZones activeZones;
    if (!get(call(bus, owner, root, daemon, "getDefaultZone"), snapshot.defaultZone, snapshot.error)
        || !get(call(bus, owner, root, zoneInterface, "getZones"), snapshot.zoneNames, snapshot.error)
        || !get(call(bus, owner, root, zoneInterface, "getActiveZones"), activeZones, snapshot.error)
        || !get(call(bus, owner, root, daemon, "listServices"), snapshot.catalog, snapshot.error))
        return snapshot;
    snapshot.zoneNames = sorted(snapshot.zoneNames);
    snapshot.catalog = sorted(snapshot.catalog);
    if (snapshot.defaultZone.isEmpty() || !snapshot.zoneNames.contains(snapshot.defaultZone)) {
        snapshot.error = tr("The default zone is missing from the firewall's zone list. Refresh to try again.");
        return snapshot;
    }
    for (const auto &name : snapshot.zoneNames) {
        const auto bindings = activeZones.value(name);
        snapshot.zones.append(QVariantMap{{"name", name}, {"interfaces", bindings.value("interfaces")},
            {"sources", bindings.value("sources")}, {"active", activeZones.contains(name)}});
    }
    snapshot.zone = snapshot.zoneNames.contains(zone) ? zone : snapshot.defaultZone;
    if (!canInspect(QStringLiteral(".config.info"))) return snapshot;
    if (!get(call(bus, owner, root, zoneInterface, "getServices", {snapshot.zone}), snapshot.runtime, snapshot.error))
        return snapshot;
    snapshot.runtime = sorted(snapshot.runtime);
    snapshot.runtimeKnown = true;
    // The permanent config object protects even getZoneByName/getServices
    // using its default org.fedoraproject.FirewallD1.config action.
    if (!canInspect(QStringLiteral(".config"))) return snapshot;
    QDBusVariant status;
    if (!get(call(bus, owner, root, "org.freedesktop.DBus.Properties", "Get", {daemon, "state"}),
             status, snapshot.error)) return snapshot;
    if (status.variant().toString() != u"RUNNING") {
        snapshot.runtimeKnown = false;
        snapshot.runtime.clear();
        snapshot.error = status.variant().toString() == u"INIT"
            ? tr("Firewalld is starting. Refresh once startup finishes.")
            : tr("Firewalld did not report a working firewall. Check the system service before editing rules.");
        return snapshot;
    }
    QDBusObjectPath path;
    if (!get(call(bus, owner, config, configInterface, "getZoneByName", {snapshot.zone}), path, snapshot.error))
        return snapshot;
    snapshot.configPath = path.path();
    if (!snapshot.configPath.startsWith(config + QStringLiteral("/zone/"))) {
        snapshot.error = tr("The firewall returned an invalid zone configuration path.");
        return snapshot;
    }
    if (!get(call(bus, owner, snapshot.configPath, configZoneInterface, "getServices"),
             snapshot.permanent, snapshot.error)) return snapshot;
    snapshot.permanent = sorted(snapshot.permanent);
    snapshot.state = QStringLiteral("ready");
    return snapshot;
}

FirewallClient::Snapshot FirewallClient::run(const QDBusConnection &bus, const Request &request)
{
    if (!bus.isConnected()) {
        Snapshot disconnected;
        disconnected.state = QStringLiteral("error");
        disconnected.error = tr("The system bus is unavailable.");
        return disconnected;
    }
    const auto ownerReply = bus.interface()->serviceOwner(daemon);
    const auto owner = ownerReply.value();
    if (owner.isEmpty()) {
        Snapshot unavailable;
        if (ownerReply.error().name() == u"org.freedesktop.DBus.Error.NameHasNoOwner") {
            unavailable.state = QStringLiteral("unavailable");
        } else {
            unavailable.state = QStringLiteral("error");
            unavailable.error = tr("Could not determine whether firewalld is running. %1").arg(ownerReply.error().message());
        }
        return unavailable;
    }
    if (request.action == Action::Read) return read(bus, owner, request.zone);
    if (owner != request.expectedOwner) {
        auto snapshot = read(bus, owner, request.zone);
        snapshot.error = tr("The firewall restarted. Review its current settings before making a change.");
        return snapshot;
    }
    if (request.action == Action::Unlock) {
        QString authError;
        const bool granted = authorized(bus, QStringLiteral(".config"), true, authError);
        auto snapshot = read(bus, owner, request.zone);
        if (!granted)
            snapshot.error = authError.isEmpty() ? tr("Authorization to manage the firewall was not granted.") : authError;
        return snapshot;
    }

    // Re-read on the same daemon instance immediately before modifying it.
    // In particular, a deleted zone must never fall back to the default here.
    auto before = read(bus, owner, request.zone);
    if (before.state != u"ready" || before.zone != request.zone) {
        if (before.error.isEmpty())
            before.error = tr("Firewall access or the selected zone changed. Review the settings and try again.");
        return before;
    }
    auto currentOwner = [&] { return bus.interface()->serviceOwner(daemon).value() == owner; };
    if (!currentOwner()) {
        before.state = QStringLiteral("error");
        before.error = tr("The firewall restarted. Refresh before editing this zone.");
        return before;
    }
    QString error;
    if (request.action == Action::ChangeDefault) {
        if (before.defaultZone != request.previousDefault) {
            before.error = tr("The default zone changed since you opened Settings. Review it and try again.");
            return before;
        }
        const auto reply = call(bus, owner, root, daemon, "setDefaultZone", {request.zone}, true);
        if (reply.type() != QDBusMessage::ReplyMessage) error = failure(reply);
    } else {
        if (request.allowed && !before.catalog.contains(request.service)) {
            before.error = tr("This service is no longer defined by the firewall.");
            return before;
        }
        const QString method = request.allowed ? QStringLiteral("addService") : QStringLiteral("removeService");
        if (before.runtime.contains(request.service) != request.allowed) {
            QVariantList args{request.zone, request.service};
            if (request.allowed) args.append(0); // zero disables firewalld's runtime expiration timer
            const auto reply = call(bus, owner, root, zoneInterface, method, args, true);
            if (reply.type() != QDBusMessage::ReplyMessage) error = failure(reply);
        }
        if (error.isEmpty() && before.permanent.contains(request.service) != request.allowed && currentOwner()) {
            const auto reply = call(bus, owner, before.configPath, configZoneInterface, method, {request.service}, true);
            if (reply.type() != QDBusMessage::ReplyMessage) error = failure(reply);
        }
    }
    // firewalld has separate live and saved operations. Report the confirmed
    // states even if one succeeds and the other is denied or interrupted.
    auto after = read(bus, owner, request.zone);
    const bool verified = after.state == u"ready" && after.zone == request.zone
        && (request.action == Action::ChangeDefault ? after.defaultZone == request.zone
            : after.runtime.contains(request.service) == request.allowed
                && after.permanent.contains(request.service) == request.allowed);
    if (!verified) {
        if (error.isEmpty()) error = after.error;
        after.error = tr("The firewall could not confirm the complete change. Review the live and saved settings before retrying.");
        if (!error.isEmpty()) after.error += QStringLiteral(" ") + error;
    }
    return after;
}

} // namespace HyprShelld
