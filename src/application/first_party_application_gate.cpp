#include "first_party_application_gate.h"
#include "component/component_configuration.h"
#include "component/builtin_component_defaults.h"
#include "component/settings_schema.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusObjectPath>
#include <QJsonDocument>
#include <functional>

namespace HyprShelld {
namespace {
constexpr auto configBus = "org.hyprshelld.Config1";
constexpr auto configPath = "/org/hyprshelld/Config1/Components";
constexpr auto configInterface = "org.hyprshelld.ComponentConfig1";
constexpr auto managerBus = "org.hyprshelld.ComponentManager1";
constexpr auto managerPath = "/org/hyprshelld/ComponentManager1";
constexpr int timeout = 3000;
QDBusMessage propertiesCall(const QString &owner = QString::fromLatin1(configBus))
{
    auto call = QDBusMessage::createMethodCall(owner,
        QString::fromLatin1(configPath), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    call << QString::fromLatin1(configInterface);
    return call;
}
QDBusMessage snapshotCall(const QString &owner)
{
    return QDBusMessage::createMethodCall(owner, QString::fromLatin1(configPath),
        QString::fromLatin1(configInterface), QStringLiteral("GetSnapshot"));
}
QDBusMessage componentCall(const QString &digest, const QString &owner = QString::fromLatin1(managerBus))
{
    auto call = QDBusMessage::createMethodCall(owner,
        QString::fromLatin1(managerPath), QString::fromLatin1(managerBus), QStringLiteral("GetComponent"));
    call << QString::fromLatin1(calendardId) << digest;
    return call;
}
QDBusMessage ownerCall(const QString &service)
{
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
    call << service;
    return call;
}
QString resolveOwner(const QDBusConnection &connection, const QString &service, const QDBusMessage &activation)
{
    QDBusReply<QString> owner = connection.call(ownerCall(service), QDBus::Block, timeout);
    if (!owner.isValid() && owner.error().name() == QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner")) {
        // A normal read can activate these existing services without starting
        // the shell target. Pin all subsequent reads to the resulting owner.
        connection.call(activation, QDBus::Block, timeout);
        owner = connection.call(ownerCall(service), QDBus::Block, timeout);
    }
    return owner.isValid() ? owner.value() : QString();
}
void request(const QDBusConnection &connection, const QDBusMessage &call, QObject *parent,
    std::function<void(QDBusMessage)> completed)
{
    auto *watcher = new QDBusPendingCallWatcher(connection.asyncCall(call, timeout), parent);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, parent,
        [watcher, completed = std::move(completed)] {
            const auto reply = watcher->reply();
            watcher->deleteLater();
            completed(reply);
        });
}
void resolveOwnerAsync(const QDBusConnection &connection, const QString &service,
    const QDBusMessage &activation, QObject *parent, std::function<void(QString)> completed)
{
    request(connection, ownerCall(service), parent,
        [connection, service, activation, parent, completed](const QDBusMessage &message) {
            const QDBusReply<QString> owner(message);
            if (owner.isValid()) { completed(owner.value()); return; }
            if (owner.error().name() != QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner")) {
                completed({}); return;
            }
            request(connection, activation, parent, [connection, service, parent, completed](const QDBusMessage &) {
                request(connection, ownerCall(service), parent, [completed](const QDBusMessage &message) {
                    const QDBusReply<QString> owner(message);
                    completed(owner.isValid() ? owner.value() : QString());
                });
            });
        });
}
ApplicationAvailability unavailable()
{
    return {.error = QStringLiteral("Calendard is unavailable. Check that HyprShelld's configuration and component services are running.")};
}
bool sameProperties(const QVariantMap &a, const QVariantMap &b)
{
    for (const auto *key : {"Available", "CatalogAvailable", "Revision", "CatalogDigest", "LoadState"})
        if (a.value(QString::fromLatin1(key)) != b.value(QString::fromLatin1(key))) return false;
    return true;
}
}

ApplicationAvailability decodeCalendardAvailability(const QVariantMap &properties,
    const QDBusMessage &snapshot, const QDBusMessage &component)
{
    auto result = unavailable();
    const auto s = snapshot.arguments();
    const auto c = component.arguments();
    if (properties.value(QStringLiteral("Available")).metaType().id() != QMetaType::Bool
        || properties.value(QStringLiteral("CatalogAvailable")).metaType().id() != QMetaType::Bool
        || !properties.value(QStringLiteral("Available")).toBool()
        || !properties.value(QStringLiteral("CatalogAvailable")).toBool()
        || snapshot.type() != QDBusMessage::ReplyMessage || s.size() != 3
        || s[0].metaType().id() != QMetaType::QByteArray
        || s[1].metaType().id() != QMetaType::ULongLong
        || s[2].metaType().id() != QMetaType::QString
        || s[1] != properties.value(QStringLiteral("Revision"))
        || s[2] != properties.value(QStringLiteral("CatalogDigest"))
        || !Components::isFullSha256Digest(s[2].toString())
        || component.type() != QDBusMessage::ReplyMessage || c.size() != 25
        || c[0].metaType().id() != QMetaType::UInt || c[0].toUInt() != 1
        || c[1].toString() != QStringLiteral("shell-application")
        || c[12].toString() != QStringLiteral("1.0")
        || c[13].toString() != QStringLiteral("process-v1")
        || !c[14].toString().isEmpty()
        || c[15].toString() != QStringLiteral("hyprshelld-calendard")
        || qdbus_cast<QStringList>(c[16]) != QStringList{QStringLiteral("--run-service")}
        || !qdbus_cast<QStringList>(c[18]).isEmpty()
        || !qdbus_cast<QStringList>(c[20]).isEmpty()
        || c[23].toString() != QStringLiteral("system")
        || c[24].toBool()
        || !Components::isFullSha256Digest(c[22].toString())) return result;
    const auto schema = Components::parseSettingsSchema(c[17].toByteArray());
    if (!schema) return result;
    Components::ConfigurationCatalog catalog;
    catalog.digest = s[2].toString();
    catalog.entries.insert(QString::fromLatin1(calendardId), {
        .packageDigest = c[22].toString(), .type = Components::ComponentType::ShellApplication,
        .origin = Components::ComponentOrigin::System, .settingsSchema = *schema.value,
        .componentApiVersion = QStringLiteral("1.0"), .runtimeKind = Components::RuntimeKind::ProcessV1,
        .activationSupported = true});
    const auto parsed = Components::parseComponentConfiguration(s[0].toByteArray(), catalog);
    if (!parsed || parsed.value->revision != s[1].toULongLong()) return result;
    const auto found = parsed.value->components.constFind(QString::fromLatin1(calendardId));
    if (found == parsed.value->components.cend() || found->packageDigest != c[22].toString()
        || !Components::isValidCalendardSettings(found->settings)) return result;
    result.available = true;
    result.enabled = found->enabled;
    result.packageDigest = found->packageDigest;
    result.settings = found->settings.toVariantMap();
    result.error = found->enabled ? QString() : QStringLiteral("Calendard is disabled. Enable it in Settings → Components → Shell Applications.");
    return result;
}

ApplicationAvailability readCalendardAvailability(const QDBusConnection &connection)
{
    if (!connection.isConnected()) return unavailable();
    const auto configOwner = resolveOwner(connection, QString::fromLatin1(configBus), propertiesCall());
    if (configOwner.isEmpty()) return unavailable();
    const auto initial = connection.call(propertiesCall(configOwner), QDBus::Block, timeout);
    const QDBusReply<QVariantMap> properties(initial);
    if (!properties.isValid()) return unavailable();
    const auto digest = properties.value().value(QStringLiteral("CatalogDigest")).toString();
    const auto managerOwner = resolveOwner(connection, QString::fromLatin1(managerBus), componentCall(digest));
    if (managerOwner.isEmpty()) return unavailable();
    const auto snapshot = connection.call(snapshotCall(configOwner), QDBus::Block, timeout);
    const auto component = connection.call(componentCall(digest, managerOwner), QDBus::Block, timeout);
    const auto final = connection.call(propertiesCall(configOwner), QDBus::Block, timeout);
    const QDBusReply<QVariantMap> current(final);
    const QDBusReply<QString> currentConfig = connection.call(ownerCall(QString::fromLatin1(configBus)), QDBus::Block, timeout);
    const QDBusReply<QString> currentManager = connection.call(ownerCall(QString::fromLatin1(managerBus)), QDBus::Block, timeout);
    if (!current.isValid() || !currentConfig.isValid() || !currentManager.isValid()
        || currentConfig.value() != configOwner || currentManager.value() != managerOwner
        || !sameProperties(properties.value(), current.value())) return unavailable();
    return decodeCalendardAvailability(properties.value(), snapshot, component);
}

bool launchCalendard(const QDBusConnection &connection, QString &error)
{
    const auto state = readCalendardAvailability(connection);
    if (!state.available || !state.enabled) { error = state.error; return false; }
    const auto owner = connection.interface()->serviceOwner(QString::fromLatin1(calendardBus));
    if (owner.isValid() && !owner.value().isEmpty()) {
        const auto reply = connection.call(QDBusMessage::createMethodCall(owner.value(),
            QString::fromLatin1(calendardPath), QString::fromLatin1(calendardBus), QStringLiteral("Activate")), QDBus::Block, timeout);
        if (reply.type() == QDBusMessage::ReplyMessage) return true;
        error = QStringLiteral("Calendard could not be brought forward: %1").arg(reply.errorMessage());
        return false;
    }
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"),
        QStringLiteral("/org/freedesktop/systemd1"), QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartUnit"));
    call << QStringLiteral("hyprshelld-calendard.service") << QStringLiteral("fail");
    const QDBusReply<QDBusObjectPath> reply = connection.call(call, QDBus::Block, timeout);
    if (!reply.isValid()) error = QStringLiteral("Calendard could not start: %1").arg(reply.error().message());
    return reply.isValid();
}

ApplicationAvailabilityObserver::ApplicationAvailabilityObserver(QDBusConnection connection, QObject *parent)
    : QObject(parent), connection_(std::move(connection)), state_(unavailable()) {}
void ApplicationAvailabilityObserver::publish(ApplicationAvailability state)
{
    if (!state.available) {
        // Keep presentation stable during an outage, without retaining launch
        // authority. Cached preferences never make available/enabled true.
        state.settings = state_.settings;
        state.packageDigest = state_.packageDigest;
    }
    state_ = std::move(state);
    emit changed();
}
void ApplicationAvailabilityObserver::start()
{
    if (started_) return;
    started_ = true;
    auto *watcher = new QDBusServiceWatcher(QString::fromLatin1(configBus),
        connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
    watcher->addWatchedService(QString::fromLatin1(managerBus));
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &ApplicationAvailabilityObserver::refresh);
    connection_.connect(QString::fromLatin1(configBus), QString::fromLatin1(configPath),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this, SLOT(refresh()));
    connection_.connect(QString::fromLatin1(managerBus), QString::fromLatin1(managerPath),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this, SLOT(refresh()));
    refresh();
}
void ApplicationAvailabilityObserver::refresh()
{
    const auto generation = ++generation_;
    publish(unavailable());
    resolveOwnerAsync(connection_, QString::fromLatin1(configBus), propertiesCall(), this,
        [this, generation](const QString &configOwner) {
            if (generation != generation_ || configOwner.isEmpty()) return;
            request(connection_, propertiesCall(configOwner), this, [this, generation, configOwner](const QDBusMessage &initial) {
                const QDBusReply<QVariantMap> properties(initial);
                if (generation != generation_ || !properties.isValid()) return;
                const auto digest = properties.value().value(QStringLiteral("CatalogDigest")).toString();
                resolveOwnerAsync(connection_, QString::fromLatin1(managerBus), componentCall(digest), this,
                    [this, generation, configOwner, properties, digest](const QString &managerOwner) {
                        if (generation != generation_ || managerOwner.isEmpty()) return;
                        request(connection_, snapshotCall(configOwner), this,
                            [this, generation, configOwner, managerOwner, properties, digest](const QDBusMessage &snapshot) {
                            if (generation != generation_) return;
                            request(connection_, componentCall(digest, managerOwner), this,
                                [this, generation, configOwner, managerOwner, properties, snapshot](const QDBusMessage &component) {
                                if (generation != generation_) return;
                                request(connection_, propertiesCall(configOwner), this,
                                    [this, generation, configOwner, managerOwner, properties, snapshot, component](const QDBusMessage &final) {
                                    const QDBusReply<QVariantMap> current(final);
                                    if (generation != generation_ || !current.isValid()
                                        || !sameProperties(properties.value(), current.value())) return;
                                    request(connection_, ownerCall(QString::fromLatin1(configBus)), this,
                                        [this, generation, configOwner, managerOwner, properties, snapshot, component](const QDBusMessage &message) {
                                        const QDBusReply<QString> owner(message);
                                        if (generation != generation_ || !owner.isValid() || owner.value() != configOwner) return;
                                        request(connection_, ownerCall(QString::fromLatin1(managerBus)), this,
                                            [this, generation, managerOwner, properties, snapshot, component](const QDBusMessage &message) {
                                            const QDBusReply<QString> owner(message);
                                            if (generation != generation_ || !owner.isValid() || owner.value() != managerOwner) return;
                                            publish(decodeCalendardAvailability(properties.value(), snapshot, component));
                                        });
                                    });
                                });
                            });
                        });
                    });
            });
        });
}
}
