#include "first_party_application_gate.h"
#include "mail_event.h"
#include "session_bus_peer.h"
#include "component/component_configuration.h"
#include "component/builtin_component_defaults.h"
#include "component/settings_schema.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusObjectPath>
#include <QDate>
#include <QEventLoop>
#include <QTimer>
#include <QJsonDocument>
#include <array>
#include <functional>

namespace HyprShelld {
namespace {
constexpr auto configBus = "org.hyprshelld.Config1";
constexpr auto configPath = "/org/hyprshelld/Config1/Components";
constexpr auto configInterface = "org.hyprshelld.ComponentConfig1";
constexpr auto managerBus = "org.hyprshelld.ComponentManager1";
constexpr auto managerPath = "/org/hyprshelld/ComponentManager1";
constexpr int timeout = 3000;
constexpr std::array protectedApplications{
    FirstPartyApplication::Calendard,
    FirstPartyApplication::Emaild,
    FirstPartyApplication::Contactsd,
    FirstPartyApplication::Files,
    FirstPartyApplication::Notepadd,
    FirstPartyApplication::Weather,
    FirstPartyApplication::Clock,
    FirstPartyApplication::Calculatord,
};
constexpr std::array descriptors{
    FirstPartyApplicationDescriptor{
        FirstPartyApplication::Calendard,
        calendardId,
        "Calendard",
        Components::calendardComponentEntrypoint,
        "hyprshelld-calendard.service",
        calendardBus,
        calendardPath,
        "io.github.CoastLineSec.HyprShelld.Calendard.desktop",
    },
    FirstPartyApplicationDescriptor{
        FirstPartyApplication::Emaild,
        emaildId,
        "Emaild",
        Components::emaildComponentEntrypoint,
        "hyprshelld-email.service",
        emaildBus,
        emaildPath,
        "io.github.CoastLineSec.HyprShelld.Email.desktop",
    },
    FirstPartyApplicationDescriptor{
        FirstPartyApplication::Contactsd,
        contactsdId,
        "Contactsd",
        Components::contactsdComponentEntrypoint,
        "hyprshelld-contacts.service",
        contactsdBus,
        contactsdPath,
        "io.github.CoastLineSec.HyprShelld.Contacts.desktop",
    },
    FirstPartyApplicationDescriptor{
        FirstPartyApplication::Files,
        filesId,
        "Files",
        Components::filesComponentEntrypoint,
        "hyprshelld-files.service",
        filesBus,
        filesPath,
        "io.github.CoastLineSec.HyprShelld.Files.desktop",
    },
    FirstPartyApplicationDescriptor{
        FirstPartyApplication::Notepadd,
        notepaddId,
        "Notepadd",
        Components::notepaddComponentEntrypoint,
        "hyprshelld-notepadd.service",
        notepaddBus,
        notepaddPath,
        "io.github.CoastLineSec.HyprShelld.Notepadd.desktop",
    },
    FirstPartyApplicationDescriptor{
        FirstPartyApplication::Weather,
        weatherdId,
        "Weather",
        Components::weatherdComponentEntrypoint,
        "hyprshelld-weather.service",
        weatherdBus,
        weatherdPath,
        "io.github.CoastLineSec.HyprShelld.Weather.desktop",
    },
    FirstPartyApplicationDescriptor{
        FirstPartyApplication::Clock,
        clockdId,
        "Clock",
        Components::clockdComponentEntrypoint,
        "hyprshelld-clock.service",
        clockdBus,
        clockdPath,
        "io.github.CoastLineSec.HyprShelld.Clock.desktop",
    },
    FirstPartyApplicationDescriptor{
        FirstPartyApplication::Calculatord,
        calculatordId,
        "Calculator",
        Components::calculatordComponentEntrypoint,
        "hyprshelld-calculatord.service",
        calculatordBus,
        calculatordPath,
        "io.github.CoastLineSec.HyprShelld.Calculator.desktop",
    },
};
constexpr std::array calendardDisableEndpoints{
    FirstPartyApplicationEndpoint{
        calendardBus,
        calendardPath,
        calendardBus,
        "Calendard",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
};
constexpr std::array emaildDisableEndpoints{
    FirstPartyApplicationEndpoint{
        emaildBus,
        emaildPath,
        emaildBus,
        "Emaild application",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
    FirstPartyApplicationEndpoint{
        "org.hyprshelld.Email1",
        "/org/hyprshelld/Email1",
        "org.hyprshelld.Email1",
        "Emaild engine",
        FirstPartyDisableProtocol::EmailEngineRetainedWorkV1,
    },
};
constexpr std::array contactsdDisableEndpoints{
    FirstPartyApplicationEndpoint{
        contactsdBus,
        contactsdPath,
        contactsdBus,
        "Contactsd application",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
    FirstPartyApplicationEndpoint{
        "org.hyprshelld.Contacts1",
        "/org/hyprshelld/Contacts1",
        "org.hyprshelld.Contacts1",
        "Contactsd engine",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
};
constexpr std::array notepaddDisableEndpoints{
    FirstPartyApplicationEndpoint{
        notepaddBus,
        notepaddPath,
        notepaddBus,
        "Notepadd",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
};
constexpr std::array weatherdDisableEndpoints{
    FirstPartyApplicationEndpoint{
        weatherdBus,
        weatherdPath,
        weatherdBus,
        "Weather",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
};
constexpr std::array clockdDisableEndpoints{
    FirstPartyApplicationEndpoint{
        clockdBus,
        clockdPath,
        clockdBus,
        "Clock",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
};
constexpr std::array calculatordDisableEndpoints{
    FirstPartyApplicationEndpoint{
        calculatordBus,
        calculatordPath,
        calculatordBus,
        "Calculator",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
};
constexpr std::array filesDisableEndpoints{
    FirstPartyApplicationEndpoint{
        filesBus,
        filesPath,
        filesBus,
        "Files",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
    FirstPartyApplicationEndpoint{
        filesEngineBus,
        filesEnginePath,
        filesEngineBus,
        "Files transfers",
        FirstPartyDisableProtocol::ApplicationBooleanV1,
    },
};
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
QDBusMessage componentCall(const FirstPartyApplication application, const QString &digest,
    const QString &owner = QString::fromLatin1(managerBus))
{
    const auto &descriptor = firstPartyApplicationDescriptor(application);
    auto call = QDBusMessage::createMethodCall(owner,
        QString::fromLatin1(managerPath), QString::fromLatin1(managerBus), QStringLiteral("GetComponent"));
    call << QString::fromLatin1(descriptor.componentId) << digest;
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
ApplicationAvailability unavailable(const FirstPartyApplication application)
{
    return {.error = QStringLiteral("%1 is unavailable. Check that HyprShelld's configuration and component services are running.")
        .arg(QString::fromLatin1(firstPartyApplicationDescriptor(application).displayName))};
}
bool startApplicationUnit(const QDBusConnection &connection,
    const FirstPartyApplicationDescriptor &descriptor, QString &error)
{
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.systemd1"),
        QStringLiteral("/org/freedesktop/systemd1"), QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartUnit"));
    call << QString::fromLatin1(descriptor.systemdUnit) << QStringLiteral("fail");
    const QDBusReply<QDBusObjectPath> reply = connection.call(call, QDBus::Block, timeout);
    if (!reply.isValid()) error = QStringLiteral("%1 could not start: %2")
        .arg(QString::fromLatin1(descriptor.displayName), reply.error().message());
    return reply.isValid();
}
bool sameProperties(const QVariantMap &a, const QVariantMap &b)
{
    for (const auto *key : {"Available", "CatalogAvailable", "Revision", "CatalogDigest", "LoadState"})
        if (a.value(QString::fromLatin1(key)) != b.value(QString::fromLatin1(key))) return false;
    return true;
}
}

const FirstPartyApplicationDescriptor &firstPartyApplicationDescriptor(
    const FirstPartyApplication application)
{
    switch (application) {
    case FirstPartyApplication::Calendard:
        return descriptors[0];
    case FirstPartyApplication::Emaild:
        return descriptors[1];
    case FirstPartyApplication::Contactsd:
        return descriptors[2];
    case FirstPartyApplication::Files:
        return descriptors[3];
    case FirstPartyApplication::Notepadd:
        return descriptors[4];
    case FirstPartyApplication::Weather:
        return descriptors[5];
    case FirstPartyApplication::Clock:
        return descriptors[6];
    case FirstPartyApplication::Calculatord:
        return descriptors[7];
    }
    Q_UNREACHABLE_RETURN(descriptors[0]);
}

std::span<const FirstPartyApplication> firstPartyApplications()
{
    return protectedApplications;
}

std::span<const FirstPartyApplicationEndpoint> firstPartyApplicationDisableEndpoints(
    const FirstPartyApplication application)
{
    switch (application) {
    case FirstPartyApplication::Calendard:
        return calendardDisableEndpoints;
    case FirstPartyApplication::Emaild:
        return emaildDisableEndpoints;
    case FirstPartyApplication::Contactsd:
        return contactsdDisableEndpoints;
    case FirstPartyApplication::Files:
        return filesDisableEndpoints;
    case FirstPartyApplication::Notepadd:
        return notepaddDisableEndpoints;
    case FirstPartyApplication::Weather:
        return weatherdDisableEndpoints;
    case FirstPartyApplication::Clock:
        return clockdDisableEndpoints;
    case FirstPartyApplication::Calculatord:
        return calculatordDisableEndpoints;
    }
    Q_UNREACHABLE_RETURN(std::span<const FirstPartyApplicationEndpoint>{});
}

ApplicationAvailability decodeApplicationAvailability(const FirstPartyApplication application,
    const QVariantMap &properties,
    const QDBusMessage &snapshot, const QDBusMessage &component)
{
    const auto &descriptor = firstPartyApplicationDescriptor(application);
    auto result = unavailable(application);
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
        || c[15].toString() != QString::fromLatin1(descriptor.entrypoint)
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
    catalog.entries.insert(QString::fromLatin1(descriptor.componentId), {
        .packageDigest = c[22].toString(), .type = Components::ComponentType::ShellApplication,
        .origin = Components::ComponentOrigin::System, .settingsSchema = *schema.value,
        .componentApiVersion = QStringLiteral("1.0"), .runtimeKind = Components::RuntimeKind::ProcessV1,
        .activationSupported = true});
    const auto parsed = Components::parseComponentConfiguration(s[0].toByteArray(), catalog);
    if (!parsed || parsed.value->revision != s[1].toULongLong()) return result;
    const auto found = parsed.value->components.constFind(QString::fromLatin1(descriptor.componentId));
    if (found == parsed.value->components.cend() || found->packageDigest != c[22].toString()
        || (application == FirstPartyApplication::Calendard
                ? !Components::isValidCalendardSettings(found->settings)
                : application == FirstPartyApplication::Emaild
                    ? !Components::isValidEmaildSettings(found->settings)
                    : !found->settings.isEmpty())) return result;
    result.available = true;
    result.enabled = found->enabled;
    result.revision = parsed.value->revision;
    result.packageDigest = found->packageDigest;
    result.settings = found->settings.toVariantMap();
    result.error = found->enabled ? QString()
        : QStringLiteral("%1 is disabled. Enable it in Settings → Components → Shell Applications.")
              .arg(QString::fromLatin1(descriptor.displayName));
    return result;
}

ApplicationAvailability decodeCalendardAvailability(const QVariantMap &properties,
    const QDBusMessage &snapshot, const QDBusMessage &component)
{
    return decodeApplicationAvailability(FirstPartyApplication::Calendard,
        properties, snapshot, component);
}

ApplicationAvailability readApplicationAvailability(const FirstPartyApplication application,
    const QDBusConnection &connection)
{
    if (!connection.isConnected()) return unavailable(application);
    const auto configOwner = resolveOwner(connection, QString::fromLatin1(configBus), propertiesCall());
    if (configOwner.isEmpty()) return unavailable(application);
    const auto initial = connection.call(propertiesCall(configOwner), QDBus::Block, timeout);
    const QDBusReply<QVariantMap> properties(initial);
    if (!properties.isValid()) return unavailable(application);
    const auto digest = properties.value().value(QStringLiteral("CatalogDigest")).toString();
    const auto managerOwner = resolveOwner(connection, QString::fromLatin1(managerBus), componentCall(application, digest));
    if (managerOwner.isEmpty()) return unavailable(application);
    const auto snapshot = connection.call(snapshotCall(configOwner), QDBus::Block, timeout);
    const auto component = connection.call(componentCall(application, digest, managerOwner), QDBus::Block, timeout);
    const auto final = connection.call(propertiesCall(configOwner), QDBus::Block, timeout);
    const QDBusReply<QVariantMap> current(final);
    const QDBusReply<QString> currentConfig = connection.call(ownerCall(QString::fromLatin1(configBus)), QDBus::Block, timeout);
    const QDBusReply<QString> currentManager = connection.call(ownerCall(QString::fromLatin1(managerBus)), QDBus::Block, timeout);
    if (!current.isValid() || !currentConfig.isValid() || !currentManager.isValid()
        || currentConfig.value() != configOwner || currentManager.value() != managerOwner
        || !sameProperties(properties.value(), current.value())) return unavailable(application);
    return decodeApplicationAvailability(application, properties.value(), snapshot, component);
}

ApplicationAvailability readCalendardAvailability(const QDBusConnection &connection)
{
    return readApplicationAvailability(FirstPartyApplication::Calendard, connection);
}

bool launchFirstPartyApplication(const FirstPartyApplication application,
    const QDBusConnection &connection, QString &error)
{
    const auto &descriptor = firstPartyApplicationDescriptor(application);
    const auto state = readApplicationAvailability(application, connection);
    if (!state.available || !state.enabled) { error = state.error; return false; }
    const auto owner = connection.interface()->serviceOwner(QString::fromLatin1(descriptor.bus));
    if (owner.isValid() && !owner.value().isEmpty()) {
        const auto reply = connection.call(QDBusMessage::createMethodCall(owner.value(),
            QString::fromLatin1(descriptor.path), QString::fromLatin1(descriptor.bus), QStringLiteral("Activate")), QDBus::Block, timeout);
        if (reply.type() == QDBusMessage::ReplyMessage) return true;
        error = QStringLiteral("%1 could not be brought forward: %2")
            .arg(QString::fromLatin1(descriptor.displayName), reply.errorMessage());
        return false;
    }
    return startApplicationUnit(connection, descriptor, error);
}

bool launchCalendard(const QDBusConnection &connection, QString &error)
{
    return launchFirstPartyApplication(FirstPartyApplication::Calendard, connection, error);
}

bool isCalendardDate(const QString &date)
{
    const auto parsed = QDate::fromString(date, Qt::ISODate);
    return parsed.isValid() && parsed.year() >= 1900 && parsed.toString(Qt::ISODate) == date;
}

static bool launchCalendarRequest(const QDBusConnection &connection, const QString &date,
                                  const QVariantMap &draft, QString &error)
{
    if (draft.isEmpty() && !isCalendardDate(date)) {
        error = QStringLiteral("Choose a calendar date between 1900-01-01 and 9999-12-31.");
        return false;
    }
    const auto state = readCalendardAvailability(connection);
    if (!state.available || !state.enabled) {
        error = state.error;
        return false;
    }
    const auto bus = QString::fromLatin1(calendardBus);
    // Subscribe before looking up the owner so a concurrent start cannot be missed.
    QDBusServiceWatcher watcher(bus, connection, QDBusServiceWatcher::WatchForRegistration);
    QEventLoop waiting;
    QObject::connect(&watcher, &QDBusServiceWatcher::serviceRegistered, &waiting, &QEventLoop::quit);
    auto owner = connection.interface()->serviceOwner(bus);
    if (!owner.isValid()) {
        if (owner.error().type() != QDBusError::ServiceUnknown
            && owner.error().name() != QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner")) {
            error = QStringLiteral("Calendard's session service is unavailable.");
            return false;
        }
        if (!startApplicationUnit(connection, firstPartyApplicationDescriptor(FirstPartyApplication::Calendard), error))
            return false;
        owner = connection.interface()->serviceOwner(bus);
        if (!owner.isValid()) {
            QTimer::singleShot(10000, &waiting, &QEventLoop::quit);
            waiting.exec();
            owner = connection.interface()->serviceOwner(bus);
        }
    }
    if (!owner.isValid() || owner.value().isEmpty()) {
        error = QStringLiteral("Calendard did not become available in time.");
        return false;
    }
    const bool review = !draft.isEmpty();
    if (review && !isSessionBusPeer(connection, owner.value(),
            firstPartyApplicationDescriptor(FirstPartyApplication::Calendard).systemdUnit, HYPRSHELLD_CALENDARD_PATH)) {
        error = QStringLiteral("Cannot verify the Calendar application. No event details were shared.");
        return false;
    }
    auto call = QDBusMessage::createMethodCall(owner.value(), QString::fromLatin1(calendardPath), bus,
        review ? QStringLiteral("ReviewMailEvent") : QStringLiteral("OpenDate"));
    if (review)
        call << QJsonDocument::fromVariant(draft).toJson(QJsonDocument::Compact);
    else
        call << date;
    const QDBusReply<bool> reply = connection.call(call, QDBus::Block, 5000);
    if (reply.isValid() && reply.value())
        return true;
    error = review ? QStringLiteral("Check Calendard for an existing review before trying again.")
                   : QStringLiteral("Calendard could not open the selected day.");
    return false;
}

bool launchCalendardDate(const QDBusConnection &connection, const QString &date, QString &error)
{
    return launchCalendarRequest(connection, date, {}, error);
}

bool launchMailEvent(const QDBusConnection &connection, const QVariantMap &draft, QString &error)
{
    if (!validMailEvent(draft)) {
        error = QStringLiteral("This event cannot be reviewed.");
        return false;
    }
    return launchCalendarRequest(connection, {}, draft, error);
}

ApplicationAvailabilityObserver::ApplicationAvailabilityObserver(QDBusConnection connection, QObject *parent)
    : ApplicationAvailabilityObserver(FirstPartyApplication::Calendard,
          std::move(connection), parent) {}
ApplicationAvailabilityObserver::ApplicationAvailabilityObserver(
    const FirstPartyApplication application, QDBusConnection connection, QObject *parent)
    : QObject(parent), application_(application), connection_(std::move(connection)),
      state_(unavailable(application)) {}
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
    publish(unavailable(application_));
    resolveOwnerAsync(connection_, QString::fromLatin1(configBus), propertiesCall(), this,
        [this, generation](const QString &configOwner) {
            if (generation != generation_ || configOwner.isEmpty()) return;
            request(connection_, propertiesCall(configOwner), this, [this, generation, configOwner](const QDBusMessage &initial) {
                const QDBusReply<QVariantMap> properties(initial);
                if (generation != generation_ || !properties.isValid()) return;
                const auto digest = properties.value().value(QStringLiteral("CatalogDigest")).toString();
                resolveOwnerAsync(connection_, QString::fromLatin1(managerBus), componentCall(application_, digest), this,
                    [this, generation, configOwner, properties, digest](const QString &managerOwner) {
                        if (generation != generation_ || managerOwner.isEmpty()) return;
                        request(connection_, snapshotCall(configOwner), this,
                            [this, generation, configOwner, managerOwner, properties, digest](const QDBusMessage &snapshot) {
                            if (generation != generation_) return;
                            request(connection_, componentCall(application_, digest, managerOwner), this,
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
                                            publish(decodeApplicationAvailability(application_, properties.value(), snapshot, component));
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
