#include "power_profiles.h"

#include <QDBusArgument>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#include <utility>

namespace HyprShelld {
namespace {
const QString modern = QStringLiteral("org.freedesktop.UPower.PowerProfiles");
const QString legacy = QStringLiteral("net.hadess.PowerProfiles");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString updates = QStringLiteral("PropertiesChanged");
const auto updateSlot = SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage));
const QStringList fields{"Profiles", "ActiveProfile", "PerformanceDegraded", "PerformanceInhibited"};
const QStringList standardProfiles{"power-saver", "balanced", "performance"};

QString pathFor(QString service)
{
    return '/' + service.replace('.', '/');
}

QList<QVariantMap> profileEntries(const QVariant &value)
{
    if (value.metaType() == QMetaType::fromType<QDBusArgument>()) {
        const auto argument = value.value<QDBusArgument>();
        if (argument.currentSignature() == QStringLiteral("aa{sv}"))
            return qdbus_cast<QList<QVariantMap>>(argument);
        return {};
    }
    return value.value<QList<QVariantMap>>();
}

QDBusMessage busRequest(const QString &method)
{
    return QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                          "org.freedesktop.DBus", method);
}

bool transientReadError(const QDBusError &error)
{
    const auto type = error.type();
    return type == QDBusError::UnknownObject || type == QDBusError::UnknownInterface
        || type == QDBusError::UnknownMethod || type == QDBusError::NoReply
        || type == QDBusError::Timeout || type == QDBusError::TimedOut;
}
}

PowerProfiles::PowerProfiles(QObject *parent) : PowerProfiles(QDBusConnection::systemBus(), parent) {}

PowerProfiles::PowerProfiles(QDBusConnection system, QObject *parent) : QObject(parent), bus_(std::move(system))
{
    watcher_.setConnection(bus_);
    watcher_.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &service, const QString &, const QString &owner) {
        if (!active_)
            return;
        if (!owner.isEmpty() && (service == service_ || !available())) {
            if (service != service_ || owner != owner_)
                useEndpoint(service, owner);
        } else if (owner.isEmpty() && service == service_) {
            discover(false);
        }
    });
    retry_.setSingleShot(true);
    retry_.setInterval(1500);
    connect(&retry_, &QTimer::timeout, this, &PowerProfiles::refresh);
}

void PowerProfiles::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    error_.clear();
    for (const auto &service : {modern, legacy}) {
        const QString signature = QStringLiteral("sa{sv}as");
        if (active) {
            watcher_.addWatchedService(service);
            bus_.connect(service, pathFor(service), properties, updates, {service}, signature, this, updateSlot);
        } else {
            watcher_.removeWatchedService(service);
            bus_.disconnect(service, pathFor(service), properties, updates, {service}, signature, this, updateSlot);
        }
    }
    if (active)
        discover(true);
    else
        useEndpoint({});
    emit activeChanged();
}

void PowerProfiles::discover(bool allowActivation)
{
    useEndpoint({});
    lookupOwner(modern, allowActivation);
}

void PowerProfiles::lookupOwner(const QString &service, bool allowActivation)
{
    const auto generation = generation_;
    auto call = busRequest("GetNameOwner");
    call << service;
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, generation, service, allowActivation] {
        watch->deleteLater();
        if (generation != generation_)
            return;
        const QDBusPendingReply<QString> reply = *watch;
        if (!reply.isError()) {
            useEndpoint(service, reply.value());
        } else if (reply.error().name() == QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner")) {
            // Use a running legacy provider before attempting to activate a modern one.
            if (service == modern)
                lookupOwner(legacy, allowActivation);
            else if (allowActivation)
                activateService(modern);
        }
    });
}

void PowerProfiles::activateService(const QString &service)
{
    const auto generation = generation_;
    auto call = busRequest("StartServiceByName");
    call << service << uint(0);
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, generation, service] {
        watch->deleteLater();
        if (generation != generation_)
            return;
        const QDBusPendingReply<uint> reply = *watch;
        if (!reply.isError())
            lookupOwner(service, false);
        else if (service == modern)
            activateService(legacy);
    });
}

void PowerProfiles::useEndpoint(const QString &service, const QString &owner)
{
    ++generation_;
    if (active_ && busy())
        error_ = tr("The power profile service changed before the selection could be confirmed.");
    service_ = service;
    owner_ = owner;
    retry_.stop();
    reading_ = false;
    refreshPending_ = false;
    confirming_ = false;
    requested_.clear();
    setSnapshot({});
    emit changed();
    if (!service_.isEmpty())
        refresh();
}

void PowerProfiles::setSnapshot(const QVariantMap &values)
{
    profiles_.clear();
    const auto entries = profileEntries(values.value("Profiles"));
    for (const auto &entry : entries) {
        const auto id = entry.value("Profile").toString();
        if (standardProfiles.contains(id) && !profiles_.contains(id))
            profiles_.append(id);
    }
    activeProfile_ = values.value("ActiveProfile").toString();
    if (!profiles_.contains(activeProfile_)) {
        profiles_.clear();
        activeProfile_.clear();
    }
    degraded_ = values.value("PerformanceDegraded").toString();
    inhibited_ = values.value("PerformanceInhibited").toString();
}

void PowerProfiles::refresh()
{
    if (service_.isEmpty())
        return;
    if (reading_) {
        refreshPending_ = true;
        return;
    }
    retry_.stop();
    reading_ = true;
    const auto generation = generation_;
    auto call = QDBusMessage::createMethodCall(owner_, pathFor(service_),
                                               properties, "GetAll");
    call << service_;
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
            setSnapshot({});
            if (transientReadError(reply.error()))
                retry_.start();
        } else {
            setSnapshot(reply.value());
        }
        if (confirming_) {
            if (reply.isError() || !available())
                error_ = tr("Could not confirm the current power profile.");
            else if (activeProfile_ != requested_)
                error_ = tr("The power profile service reported a different profile.");
            confirming_ = false;
            requested_.clear();
        }
        emit changed();
    });
}

void PowerProfiles::propertiesChanged(const QString &interface, const QVariantMap &changedValues,
                                      const QStringList &invalidated, const QDBusMessage &message)
{
    if (interface != service_ || message.service() != owner_)
        return;
    for (const auto &field : fields) {
        if (changedValues.contains(field) || invalidated.contains(field)) {
            refresh();
            return;
        }
    }
}

void PowerProfiles::selectProfile(const QString &profile)
{
    if (owner_.isEmpty() || !profiles_.contains(profile) || profile == activeProfile_ || busy()
        || (profile == QStringLiteral("performance") && !inhibited_.isEmpty()))
        return;
    requested_ = profile;
    error_.clear();
    const auto generation = generation_;
    auto call = QDBusMessage::createMethodCall(owner_, pathFor(service_), properties, "Set");
    call << service_ << QStringLiteral("ActiveProfile") << QVariant::fromValue(QDBusVariant(profile));
    call.setInteractiveAuthorizationAllowed(true);
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 120000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, generation] {
        watch->deleteLater();
        if (generation != generation_)
            return;
        const QDBusPendingReply<> reply = *watch;
        if (reply.isError()) {
            const auto error = reply.error();
            if (error.type() == QDBusError::AccessDenied || error.name().endsWith("NotAuthorized")
                || error.name().endsWith("InteractiveAuthorizationRequired"))
                error_ = tr("Permission to change the power profile was denied.");
            else
                error_ = tr("Could not change the power profile.");
            requested_.clear();
        } else {
            // Use a read issued after Set, even when a property signal arrived first.
            confirming_ = true;
        }
        refresh();
        emit changed();
    });
    emit changed();
}

} // namespace HyprShelld
