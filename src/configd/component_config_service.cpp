#include "component_config_service.h"
#include "application/first_party_application_gate.h"
#include "application/session_bus_peer.h"

#include <QDBusMessage>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDebug>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUuid>
#include <QVariantMap>

#include <limits>
#include <utility>

namespace HyprShelld {
namespace {

const QString interfaceName = QStringLiteral("org.hyprshelld.ComponentConfig1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Config1/Components");
const QString errorPrefix = QStringLiteral("org.hyprshelld.ComponentConfig1.Error.");
constexpr int applicationDisableTimeoutMilliseconds = 5000;

struct PreparedApplicationEndpoint final {
    const FirstPartyApplicationEndpoint *endpoint = nullptr;
    QString owner;
    QString requestId;
    qulonglong componentGeneration = 0;
};

[[nodiscard]] bool ownerMatches(
    const QDBusConnection &connection,
    const FirstPartyApplicationEndpoint &endpoint,
    const QString &expectedOwner
)
{
    if (!connection.interface()) {
        return false;
    }
    const auto current = connection.interface()->serviceOwner(
        QString::fromLatin1(endpoint.bus)
    );
    return current.isValid()
        && !current.value().isEmpty()
        && current.value() == expectedOwner;
}

[[nodiscard]] bool startServiceBounded(
    const QDBusConnection &connection,
    const QString &service
)
{
    auto call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("StartServiceByName")
    );
    call << service << quint32(0);
    const QDBusReply<quint32> reply = connection.call(
        call,
        QDBus::Block,
        applicationDisableTimeoutMilliseconds
    );
    return reply.isValid() && (reply.value() == 1 || reply.value() == 2);
}

[[nodiscard]] bool exactEmailPrepareAck(
    const QVariantMap &ack,
    const QString &requestId,
    const qulonglong componentGeneration
)
{
    return ack.size() == 8
        && ack.value(QStringLiteral("version")).metaType().id() == QMetaType::UInt
        && ack.value(QStringLiteral("version")).toUInt() == 1
        && ack.value(QStringLiteral("requestId")).metaType().id() == QMetaType::QString
        && ack.value(QStringLiteral("requestId")).toString() == requestId
        && ack.value(QStringLiteral("componentGeneration")).metaType().id() == QMetaType::ULongLong
        && ack.value(QStringLiteral("componentGeneration")).toULongLong() == componentGeneration
        && ack.value(QStringLiteral("state")).metaType().id() == QMetaType::QString
        && ack.value(QStringLiteral("state")).toString() == QStringLiteral("prepared")
        && ack.value(QStringLiteral("safeToDisable")).metaType().id() == QMetaType::Bool
        && ack.value(QStringLiteral("safeToDisable")).toBool()
        && ack.value(QStringLiteral("draftsRetained")).metaType().id() == QMetaType::Bool
        && ack.value(QStringLiteral("draftsRetained")).toBool()
        && ack.value(QStringLiteral("outboxRetained")).metaType().id() == QMetaType::Bool
        && ack.value(QStringLiteral("outboxRetained")).toBool()
        && ack.value(QStringLiteral("unknownSubmissionCount")).metaType().id() == QMetaType::ULongLong
        && ack.value(QStringLiteral("unknownSubmissionCount")).toULongLong() == 0;
}

[[nodiscard]] bool exactEmailCancelAck(
    const QVariantMap &ack,
    const QString &requestId,
    const qulonglong componentGeneration
)
{
    return ack.size() == 4
        && ack.value(QStringLiteral("version")).metaType().id() == QMetaType::UInt
        && ack.value(QStringLiteral("version")).toUInt() == 1
        && ack.value(QStringLiteral("requestId")).metaType().id() == QMetaType::QString
        && ack.value(QStringLiteral("requestId")).toString() == requestId
        && ack.value(QStringLiteral("componentGeneration")).metaType().id() == QMetaType::ULongLong
        && ack.value(QStringLiteral("componentGeneration")).toULongLong() == componentGeneration
        && ack.value(QStringLiteral("state")).metaType().id() == QMetaType::QString
        && ack.value(QStringLiteral("state")).toString() == QStringLiteral("cancelled");
}

void cancelPreparedEndpoints(
    const QDBusConnection &connection,
    const QVector<PreparedApplicationEndpoint> &prepared
)
{
    for (auto iterator = prepared.crbegin(); iterator != prepared.crend(); ++iterator) {
        const auto &record = *iterator;
        const auto &endpoint = *record.endpoint;
        auto call = QDBusMessage::createMethodCall(
            record.owner,
            QString::fromLatin1(endpoint.path),
            QString::fromLatin1(endpoint.interfaceName),
            QStringLiteral("CancelDisable")
        );
        if (endpoint.disableProtocol
            == FirstPartyDisableProtocol::EmailEngineRetainedWorkV1) {
            call << record.requestId
                 << QVariant::fromValue<qulonglong>(record.componentGeneration);
            const QDBusReply<QVariantMap> reply = connection.call(
                call,
                QDBus::Block,
                applicationDisableTimeoutMilliseconds
            );
            if (!reply.isValid()
                || !exactEmailCancelAck(
                    reply.value(),
                    record.requestId,
                    record.componentGeneration
                )) {
                qWarning().noquote()
                    << QStringLiteral("%1 did not acknowledge disable cancellation")
                           .arg(QString::fromLatin1(endpoint.displayName));
            }
            continue;
        }
        const auto reply = connection.call(
            call,
            QDBus::Block,
            applicationDisableTimeoutMilliseconds
        );
        if (reply.type() != QDBusMessage::ReplyMessage) {
            qWarning().noquote()
                << QStringLiteral("%1 did not acknowledge disable cancellation")
                       .arg(QString::fromLatin1(endpoint.displayName));
        }
    }
}

QString placementOf(
    const Components::ComponentConfiguration &configuration,
    const QString &instanceId
)
{
    for (auto layout = configuration.bars.constBegin();
         layout != configuration.bars.constEnd(); ++layout) {
        for (const auto &[name, instances] : {
                 std::pair{QStringLiteral("start"), layout->start},
                 std::pair{QStringLiteral("center"), layout->center},
                 std::pair{QStringLiteral("end"), layout->end},
             }) {
            const auto index = instances.indexOf(instanceId);
            if (index >= 0) {
                return layout.key() + QLatin1Char('/')
                    + layout->outputs.mode + QLatin1Char('/')
                    + layout->outputs.names.join(QLatin1Char('\n'))
                    + QLatin1Char('/') + name
                    + QLatin1Char('/') + QString::number(index);
            }
        }
    }
    return {};
}

} // namespace

ComponentConfigService::ComponentConfigService(
    ComponentStore store,
    QDBusConnection connection,
    std::optional<LegacyWorkspaceSettings> legacyWorkspaceSettings,
    QObject *parent,
    CoordinatorPeerCheck coordinatorPeerCheck
)
    : QObject(parent)
    , store_(std::move(store))
    , connection_(std::move(connection))
    , coordinatorPeerCheck_(coordinatorPeerCheck ? std::move(coordinatorPeerCheck)
          : CoordinatorPeerCheck([](const QDBusConnection &bus, const QString &owner) {
              return isSessionBusPeer(bus, owner, "hyprshelld.service");
          }))
    , legacyWorkspaceSettings_(std::move(legacyWorkspaceSettings))
{
}

bool ComponentConfigService::available() const
{
    return available_;
}

bool ComponentConfigService::catalogAvailable() const
{
    return catalogAvailable_;
}

qulonglong ComponentConfigService::revision() const
{
    return available_ ? state_.revision : 0;
}

QString ComponentConfigService::catalogDigest() const
{
    return catalogDigest_;
}

QString ComponentConfigService::loadState() const
{
    return loadState_;
}

void ComponentConfigService::applyCatalog(
    Components::ConfigurationCatalog catalog
)
{
    if (!Components::isFullSha256Digest(catalog.digest)) {
        setCatalogUnavailable();
        return;
    }

    const bool establishing = !available_ || !catalogAvailable_;
    QVariantMap changed;
    if (!loadedOnce_) {
        const auto loaded = store_.load(catalog, legacyWorkspaceSettings_);
        state_ = loaded.state;
        writable_ = loaded.writable;
        loadedOnce_ = loaded.available;
        if (loadedOnce_) {
            legacyWorkspaceSettings_.reset();
        }
        if (available_ != loaded.available) {
            available_ = loaded.available;
            changed.insert(QStringLiteral("Available"), available_);
        }
        const auto nextLoadState = componentLoadStateName(loaded.loadState);
        if (loadState_ != nextLoadState) {
            loadState_ = nextLoadState;
            changed.insert(QStringLiteral("LoadState"), loadState_);
        }
        if (available_) {
            changed.insert(
                QStringLiteral("Revision"),
                QVariant::fromValue<qulonglong>(state_.revision)
            );
        }
    } else if (available_ && !writable_) {
        const auto retried = store_.load(catalog);
        if (retried.available
            && (retried.state == state_
                || store_.recognizesMigration(
                    state_, retried.state, catalog
                ))) {
            if (retried.state != state_) {
                state_ = retried.state;
                changed.insert(
                    QStringLiteral("Revision"),
                    QVariant::fromValue<qulonglong>(state_.revision)
                );
            }
            writable_ = retried.writable;
            const auto nextLoadState = componentLoadStateName(
                retried.loadState
            );
            if (loadState_ != nextLoadState) {
                loadState_ = nextLoadState;
                changed.insert(QStringLiteral("LoadState"), loadState_);
            }
        }
    } else if (available_) {
        const auto migrated = store_.migrate(state_, catalog);
        if (migrated.changed) {
            state_ = migrated.state;
            changed.insert(
                QStringLiteral("Revision"),
                QVariant::fromValue<qulonglong>(state_.revision)
            );
        }
        if (!migrated.writable) {
            writable_ = false;
            const auto unavailable = componentLoadStateName(
                ComponentLoadState::Unavailable
            );
            if (loadState_ != unavailable) {
                loadState_ = unavailable;
                changed.insert(QStringLiteral("LoadState"), loadState_);
            }
        }
    }

    if (loadedOnce_ && available_) {
        const auto revalidated = Components::parseComponentConfiguration(
            QByteArrayView(Components::serializeComponentConfiguration(state_)),
            catalog
        );
        if (!revalidated || *revalidated.value != state_) {
            setCatalogUnavailable();
            return;
        }
    }

    if (!catalogAvailable_) {
        catalogAvailable_ = true;
        changed.insert(QStringLiteral("CatalogAvailable"), true);
    }
    if (catalogDigest_ != catalog.digest) {
        catalogDigest_ = catalog.digest;
        changed.insert(QStringLiteral("CatalogDigest"), catalogDigest_);
    }
    catalog_ = std::move(catalog);

    publishProperties(changed);
    if (available_) {
        emit authoritativeSnapshotEstablished();
        if (establishing)
            resumeScheduledApplications();
    }
}

void ComponentConfigService::setCatalogUnavailable()
{
    if (!catalogAvailable_) {
        return;
    }
    catalogAvailable_ = false;
    publishProperties({{QStringLiteral("CatalogAvailable"), false}});
}

QByteArray ComponentConfigService::GetSnapshot(
    qulonglong &snapshotRevision,
    QString &snapshotCatalogDigest
) const
{
    if (!available_) {
        reportError(
            errorPrefix + QStringLiteral("Unavailable"),
            QStringLiteral("Component configuration is unavailable")
        );
        snapshotRevision = 0;
        snapshotCatalogDigest.clear();
        return {};
    }
    snapshotRevision = state_.revision;
    snapshotCatalogDigest = catalogDigest_;
    return Components::serializeComponentConfiguration(state_);
}

bool ComponentConfigService::callerOwnsService(const QString &serviceName) const
{
    if (!calledFromDBus() || !connection_.interface())
        return false;
    const auto owner = connection_.interface()->serviceOwner(serviceName);
    return owner.isValid() && !owner.value().isEmpty() && message().service() == owner.value();
}

bool ComponentConfigService::acceptsPlugin(const QString &id, const QString &digest, const QString &operation) const
{
    if (!callerOwnsService(QStringLiteral("org.hyprshelld.Coordinator1"))
        || !coordinatorPeerCheck_(connection_, message().service())) {
        reportError(errorPrefix + QStringLiteral("AccessDenied"),
                    QStringLiteral("Only the coordinator may access plugin permission decisions"));
        return false;
    }
    if (!available_ || !writable_ || !catalogAvailable_) {
        reportError(errorPrefix + QStringLiteral("Unavailable"), QStringLiteral("Component configuration is unavailable"));
        return false;
    }
    const auto entry = catalog_.entries.constFind(id);
    if (operation != QLatin1StringView(Components::approximateLocationCapability)
        || entry == catalog_.entries.cend() || entry->origin != Components::ComponentOrigin::User
        || entry->runtimeKind != Components::RuntimeKind::DeclarativeAreaV1
        || entry->type != Components::ComponentType::BarWidget || !entry->activationSupported
        || entry->packageDigest != digest || !entry->requestedCapabilities.contains(operation)) {
        reportError(errorPrefix + QStringLiteral("InvalidPackage"),
                    QStringLiteral("The installed package does not declare this operation"));
        return false;
    }
    return true;
}

bool ComponentConfigService::acceptsPluginInstance(const QString &id, const QString &digest, const QString &instanceId,
                                                    qulonglong expectedConfigurationRevision) const
{
    const auto desired = state_.components.constFind(id);
    const auto instance = state_.instances.constFind(instanceId);
    const auto bar = state_.bars.constFind(QStringLiteral("main"));
    if (state_.revision != expectedConfigurationRevision || desired == state_.components.cend()
        || desired->packageDigest != digest || !desired->enabled || instance == state_.instances.cend()
        || !instance->enabled || instance->componentId != id || bar == state_.bars.cend()
        || !(bar->start.contains(instanceId) || bar->center.contains(instanceId) || bar->end.contains(instanceId))) {
        reportError(errorPrefix + QStringLiteral("InactiveInstance"),
                    QStringLiteral("The requesting plugin instance is no longer active at that revision"));
        return false;
    }
    return true;
}

QString ComponentConfigService::GetPluginDecision(const QString &id, const QString &digest, const QString &operation) const
{
    if (!acceptsPlugin(id, digest, operation))
        return {};
    QString error;
    const auto decision = store_.pluginDecision(id, digest, operation, error);
    if (decision.isEmpty())
        reportError(errorPrefix + QStringLiteral("PersistenceFailed"), error);
    return decision;
}

QString ComponentConfigService::GetActivePluginDecision(const QString &id, const QString &digest, const QString &operation,
                                                       const QString &instanceId, qulonglong expectedConfigurationRevision) const
{
    if (!acceptsPlugin(id, digest, operation) || !acceptsPluginInstance(id, digest, instanceId, expectedConfigurationRevision))
        return {};
    QString error;
    const auto decision = store_.pluginDecision(id, digest, operation, error);
    if (decision.isEmpty())
        reportError(errorPrefix + QStringLiteral("PersistenceFailed"), error);
    return decision;
}

bool ComponentConfigService::SetPluginDecision(const QString &id, const QString &digest, const QString &operation,
                                              const QString &expectedDecision, const QString &decision,
                                              const QString &instanceId, qulonglong expectedConfigurationRevision)
{
    if (!acceptsPlugin(id, digest, operation))
        return false;
    if (decision == QStringLiteral("ask")) {
        if (!instanceId.isEmpty() || expectedConfigurationRevision != 0) {
            reportError(errorPrefix + QStringLiteral("InvalidDecision"), QStringLiteral("Reset the installed package decision"));
            return false;
        }
    } else if (decision == QStringLiteral("deny") || decision == QStringLiteral("allow-while-using")) {
        if (!acceptsPluginInstance(id, digest, instanceId, expectedConfigurationRevision))
            return false;
    } else {
        reportError(errorPrefix + QStringLiteral("InvalidDecision"), QStringLiteral("Unknown persistent permission choice"));
        return false;
    }
    QString error;
    const auto current = store_.pluginDecision(id, digest, operation, error);
    if (current.isEmpty()) {
        reportError(errorPrefix + QStringLiteral("PersistenceFailed"), error);
        return false;
    }
    if (current != expectedDecision) {
        reportError(errorPrefix + QStringLiteral("StaleDecision"), QStringLiteral("The permission decision changed"));
        return false;
    }
    if (!store_.savePluginDecision(id, digest, operation, decision, error)) {
        reportError(errorPrefix + QStringLiteral("PersistenceFailed"), error);
        return false;
    }
    return true;
}

QString ComponentConfigService::GetManualArea(const QString &id, const QString &digest, const QString &instanceId,
                                              qulonglong revision) const
{
    if (!acceptsPlugin(id, digest, QString::fromLatin1(Components::approximateLocationCapability))
        || !acceptsPluginInstance(id, digest, instanceId, revision))
        return {};
    QString error;
    const auto label = store_.manualArea(id, digest, error);
    if (!error.isEmpty())
        reportError(errorPrefix + QStringLiteral("Unavailable"), error);
    return label;
}

bool ComponentConfigService::SetManualArea(const QString &id, const QString &digest, const QString &instanceId,
                                          qulonglong revision, const QString &label)
{
    if (!acceptsPlugin(id, digest, QString::fromLatin1(Components::approximateLocationCapability))
        || !acceptsPluginInstance(id, digest, instanceId, revision))
        return false;
    QString error;
    if (!store_.saveManualArea(id, digest, label, error)) {
        reportError(errorPrefix + QStringLiteral("SaveFailed"), error);
        return false;
    }
    return true;
}

bool ComponentConfigService::ClearPackageActivation(
    const QString &componentId, const QString &matchingDesiredDigest,
    const QString &expectedCatalogDigest
)
{
    if (!callerOwnsService(QStringLiteral("org.hyprshelld.ComponentManager1"))) {
        reportError(errorPrefix + QStringLiteral("AccessDenied"),
                    QStringLiteral("Only the component manager may clear package activation"));
        return false;
    }
    if (!available_ || !writable_ || !catalogAvailable_
        || catalog_.digest != expectedCatalogDigest) {
        reportError(errorPrefix + QStringLiteral("Unavailable"),
                    QStringLiteral("Component configuration must be writable and match the current catalog"));
        return false;
    }
    const auto installed = catalog_.entries.constFind(componentId);
    const bool removing = matchingDesiredDigest.isEmpty();
    if (!Components::isValidComponentId(componentId)
        || componentId.startsWith(QLatin1StringView(Components::builtinIdPrefix))
        || (installed != catalog_.entries.cend() && installed->origin != Components::ComponentOrigin::User)
        || (removing && installed == catalog_.entries.cend())
        || (!removing && !Components::isFullSha256Digest(matchingDesiredDigest))) {
        reportError(errorPrefix + QStringLiteral("InvalidPackage"),
                    QStringLiteral("The requested activation record is not a community package"));
        return false;
    }
    auto next = state_;
    auto record = next.components.find(componentId);
    // In-flight operations belong to the outgoing version. Withdraw its
    // active instance before Componentd publishes the replacement catalog.
    const bool replacingInteractiveWidget = installed != catalog_.entries.cend()
        && (installed->runtimeKind == Components::RuntimeKind::DeclarativeAreaV1
            || installed->runtimeKind == Components::RuntimeKind::DeclarativeConverterV1)
        && installed->packageDigest != matchingDesiredDigest;
    const bool changed = record != next.components.end()
        && (removing || record->packageDigest == matchingDesiredDigest
            || (replacingInteractiveWidget && record->packageDigest == installed->packageDigest))
        && (record->enabled || !record->grantedCapabilities.isEmpty());
    if (changed) {
        if (next.revision == std::numeric_limits<quint64>::max()) {
            reportError(errorPrefix + QStringLiteral("RevisionExhausted"),
                        QStringLiteral("The component configuration revision is exhausted"));
            return false;
        }
        record->enabled = false;
        record->grantedCapabilities.clear();
        ++next.revision;
    }
    QString error;
    // A previous ordinary settings write may have left an older recovery copy,
    // even when the active record is already disabled or absent.
    if (!store_.forgetPluginState(componentId, error) || !store_.persistRevocation(next, error)) {
        reportError(errorPrefix + QStringLiteral("PersistenceFailed"), error);
        return false;
    }
    if (changed) {
        state_ = std::move(next);
        publishProperties({
            {QStringLiteral("Revision"), QVariant::fromValue<qulonglong>(state_.revision)}
        });
    }
    return true;
}

qulonglong ComponentConfigService::ReplaceSnapshot(
    const qulonglong expectedRevision,
    const QString &expectedCatalogDigest,
    const QByteArray &candidateSnapshot
)
{
    if (!available_ || !writable_) {
        reportError(
            errorPrefix + QStringLiteral("Unavailable"),
            QStringLiteral("Component configuration is not writable")
        );
        return revision();
    }
    if (!catalogAvailable_) {
        reportError(
            errorPrefix + QStringLiteral("CatalogUnavailable"),
            QStringLiteral("The authoritative component catalog is unavailable")
        );
        return revision();
    }
    if (expectedRevision != state_.revision) {
        reportError(
            errorPrefix + QStringLiteral("StaleRevision"),
            QStringLiteral("The component configuration changed; read it again")
        );
        return revision();
    }
    if (expectedCatalogDigest != catalog_.digest) {
        reportError(
            errorPrefix + QStringLiteral("StaleCatalogDigest"),
            QStringLiteral("The component catalog changed; read it again")
        );
        return revision();
    }

    auto parsed = Components::parseComponentConfiguration(
        QByteArrayView(candidateSnapshot),
        catalog_
    );
    if (!parsed || parsed.value->revision != expectedRevision) {
        reportError(
            errorPrefix + QStringLiteral("InvalidSnapshot"),
            !parsed
                ? QStringLiteral("The proposed component configuration is invalid")
                : QStringLiteral("The embedded revision does not match the expected revision")
        );
        return revision();
    }

    QString stateError;
    if (!preservesProtectedState(*parsed.value, stateError)) {
        reportError(
            errorPrefix + QStringLiteral("InvalidSnapshot"),
            stateError
        );
        return revision();
    }

    if (*parsed.value == state_) {
        return revision();
    }
    if (state_.revision == std::numeric_limits<quint64>::max()) {
        reportError(
            errorPrefix + QStringLiteral("RevisionExhausted"),
            QStringLiteral("The component configuration revision is exhausted")
        );
        return revision();
    }

    auto next = std::move(*parsed.value);
    next.revision = state_.revision + 1;
    QString error;
    // Protected first-party applications must quiesce before their single
    // component toggle is persisted. The catalog and protocol list are closed:
    // no component- or caller-provided service, path or method is invoked.
    QVector<PreparedApplicationEndpoint> preparedEndpoints;
    for (const auto application : firstPartyApplications()) {
        const auto &descriptor = firstPartyApplicationDescriptor(application);
        const auto componentId = QString::fromLatin1(descriptor.componentId);
        const auto current = state_.components.constFind(componentId);
        const auto candidate = next.components.constFind(componentId);
        if (current == state_.components.cend()
            || candidate == next.components.cend()
            || !current->enabled
            || candidate->enabled) {
            continue;
        }
        if (!connection_.isConnected() || !connection_.interface()) {
            cancelPreparedEndpoints(connection_, preparedEndpoints);
            reportError(
                errorPrefix + QStringLiteral("ApplicationUnavailable"),
                QStringLiteral("Could not verify that %1 is safe to disable. Try again.")
                    .arg(QString::fromLatin1(descriptor.displayName))
            );
            return revision();
        }

        for (const auto &endpoint : firstPartyApplicationDisableEndpoints(application)) {
            auto owner = connection_.interface()->serviceOwner(
                QString::fromLatin1(endpoint.bus)
            );
            if (!owner.isValid()) {
                if (owner.error().name()
                    == QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner")) {
                    if (endpoint.disableProtocol
                        == FirstPartyDisableProtocol::ApplicationBooleanV1) {
                        // An unopened presentation process owns no durable work.
                        // Do not activate a window merely to disable it.
                        continue;
                    }
                    // The Email engine owns retained drafts/outbox state even
                    // while stopped. Activate only this fixed, closed endpoint
                    // and then address its unique owner for the transaction.
                    if (!startServiceBounded(
                            connection_, QString::fromLatin1(endpoint.bus))) {
                        cancelPreparedEndpoints(connection_, preparedEndpoints);
                        reportError(
                            errorPrefix + QStringLiteral("ApplicationUnavailable"),
                            QStringLiteral("Could not start %1 to verify retained work. Try again.")
                                .arg(QString::fromLatin1(endpoint.displayName))
                        );
                        return revision();
                    }
                    owner = connection_.interface()->serviceOwner(
                        QString::fromLatin1(endpoint.bus)
                    );
                    if (!owner.isValid() || owner.value().isEmpty()) {
                        cancelPreparedEndpoints(connection_, preparedEndpoints);
                        reportError(
                            errorPrefix + QStringLiteral("ApplicationUnavailable"),
                            QStringLiteral("Could not verify the owner of %1. Try again.")
                                .arg(QString::fromLatin1(endpoint.displayName))
                        );
                        return revision();
                    }
                } else {
                    cancelPreparedEndpoints(connection_, preparedEndpoints);
                    reportError(
                        errorPrefix + QStringLiteral("ApplicationUnavailable"),
                        QStringLiteral("Could not verify that %1 is safe to disable. Try again.")
                            .arg(QString::fromLatin1(endpoint.displayName))
                    );
                    return revision();
                }
            }
            if (owner.value().isEmpty()) {
                if (endpoint.disableProtocol
                    == FirstPartyDisableProtocol::ApplicationBooleanV1) {
                    continue;
                }
                cancelPreparedEndpoints(connection_, preparedEndpoints);
                reportError(
                    errorPrefix + QStringLiteral("ApplicationUnavailable"),
                    QStringLiteral("Could not verify the owner of %1. Try again.")
                        .arg(QString::fromLatin1(endpoint.displayName))
                );
                return revision();
            }

            PreparedApplicationEndpoint record{
                .endpoint = &endpoint,
                .owner = owner.value(),
                .componentGeneration = next.revision,
            };
            auto call = QDBusMessage::createMethodCall(
                record.owner,
                QString::fromLatin1(endpoint.path),
                QString::fromLatin1(endpoint.interfaceName),
                QStringLiteral("PrepareDisable")
            );
            if (endpoint.disableProtocol
                == FirstPartyDisableProtocol::EmailEngineRetainedWorkV1) {
                record.requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
                call << record.requestId
                     << QVariant::fromValue<qulonglong>(record.componentGeneration);
                preparedEndpoints.append(record);
                const QDBusReply<QVariantMap> prepared = connection_.call(
                    call,
                    QDBus::Block,
                    applicationDisableTimeoutMilliseconds
                );
                if (!prepared.isValid()
                    || !exactEmailPrepareAck(
                        prepared.value(),
                        record.requestId,
                        record.componentGeneration
                    )
                    || !ownerMatches(connection_, endpoint, record.owner)) {
                    cancelPreparedEndpoints(connection_, preparedEndpoints);
                    reportError(
                        errorPrefix + QStringLiteral("ApplicationBusy"),
                        QStringLiteral("Emaild could not confirm that drafts and outbox work are retained with no unknown submission. Resolve Emaild's pending work, then try disabling it again.")
                    );
                    return revision();
                }
                continue;
            }

            preparedEndpoints.append(record);
            const QDBusReply<bool> prepared = connection_.call(
                call,
                QDBus::Block,
                applicationDisableTimeoutMilliseconds
            );
            if (!prepared.isValid() || !prepared.value()
                || !ownerMatches(connection_, endpoint, record.owner)) {
                cancelPreparedEndpoints(connection_, preparedEndpoints);
                reportError(
                    errorPrefix + QStringLiteral("ApplicationBusy"),
                    QStringLiteral("%1 has unsaved changes or is busy. Save or discard its edits, then try disabling it again.")
                        .arg(QString::fromLatin1(endpoint.displayName))
                );
                return revision();
            }
        }
    }
    if (!store_.persist(state_, next, error)) {
        cancelPreparedEndpoints(connection_, preparedEndpoints);
        reportError(
            errorPrefix + QStringLiteral("PersistenceFailed"),
            error
        );
        return revision();
    }
    const auto email = QString::fromLatin1(firstPartyApplicationDescriptor(
        FirstPartyApplication::Emaild).componentId);
    const bool enablingMail = !state_.components.value(email).enabled
        && next.components.value(email).enabled;
    const auto contacts = QString::fromLatin1(firstPartyApplicationDescriptor(
        FirstPartyApplication::Contactsd).componentId);
    const bool enablingContacts = !state_.components.value(contacts).enabled
        && next.components.value(contacts).enabled;
    state_ = std::move(next);
    if (enablingMail || enablingContacts)
        resumeScheduledApplications(enablingMail, enablingContacts);
    publishProperties({
        {QStringLiteral("Revision"),
         QVariant::fromValue<qulonglong>(state_.revision)},
    });
    return revision();
}

void ComponentConfigService::resumeScheduledApplications(bool mail, bool contacts)
{
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (!available_ || !catalogAvailable_ || data.isEmpty())
        return;
    const auto resume = [&](FirstPartyApplication app, const QString &directory, const QString &name) {
        const auto id = QString::fromLatin1(firstPartyApplicationDescriptor(app).componentId);
        const auto desired = state_.components.constFind(id);
        if (desired == state_.components.cend() || !desired->enabled || !catalog_.entries.contains(id))
            return;
        const QFileInfo hint(data + QStringLiteral("/hyprshelld/") + directory + QStringLiteral("/background"));
        if (!hint.isFile() || hint.isSymLink() || hint.size() != 0)
            return;
        // The hint wakes only a known engine. It must recheck grants,
        // schedules and current conditions before transferring any data.
        auto call = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
            QStringLiteral("org.freedesktop.DBus"), QStringLiteral("StartServiceByName"));
        call << name << quint32(0);
        connection_.asyncCall(call, 5000);
    };
    if (mail)
        resume(FirstPartyApplication::Emaild, QStringLiteral("emaild"), QStringLiteral("org.hyprshelld.Email1"));
    if (contacts)
        resume(FirstPartyApplication::Contactsd, QStringLiteral("contactsd"), QStringLiteral("org.hyprshelld.Contacts1"));
}

void ComponentConfigService::reportError(
    const QString &name,
    const QString &message
) const
{
    if (calledFromDBus()) {
        sendErrorReply(name, message);
    }
}

void ComponentConfigService::publishProperties(
    const QVariantMap &changed
) const
{
    if (changed.isEmpty()) {
        return;
    }
    auto signal = QDBusMessage::createSignal(
        objectPath,
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged")
    );
    signal.setArguments({interfaceName, changed, QStringList()});
    connection_.send(signal);
}

bool ComponentConfigService::preservesProtectedState(
    const Components::ComponentConfiguration &candidate,
    QString &error
) const
{
    QSet<QString> dormantIds;
    for (auto desired = state_.components.constBegin();
         desired != state_.components.constEnd(); ++desired) {
        const auto live = catalog_.entries.constFind(desired.key());
        const auto dormant = live == catalog_.entries.cend()
            || live->packageDigest != desired->packageDigest;
        if (!dormant) {
            continue;
        }
        dormantIds.insert(desired.key());
        const auto proposed = candidate.components.constFind(desired.key());
        const auto adoptsUpdatedUserPackage =
            proposed != candidate.components.cend()
            && live != catalog_.entries.cend()
            && live->origin == Components::ComponentOrigin::User
            && desired->packageDigest != live->packageDigest
            && proposed->packageDigest == live->packageDigest
            && !proposed->enabled
            && proposed->grantedCapabilities.isEmpty();
        if (proposed == candidate.components.cend()
            || (*proposed != *desired && !adoptsUpdatedUserPackage)) {
            error = QStringLiteral(
                "Dormant component records must be preserved unchanged"
            );
            return false;
        }
        for (auto instance = state_.instances.constBegin();
             instance != state_.instances.constEnd(); ++instance) {
            if (instance->componentId != desired.key()) {
                continue;
            }
            const auto proposedInstance = candidate.instances.constFind(instance.key());
            if (proposedInstance == candidate.instances.cend()
                || *proposedInstance != *instance
                || placementOf(candidate, instance.key())
                    != placementOf(state_, instance.key())) {
                error = QStringLiteral(
                    "Dormant instances and placements must be preserved unchanged"
                );
                return false;
            }
            for (auto layout = state_.bars.constBegin();
                 layout != state_.bars.constEnd(); ++layout) {
                if (!layout->start.contains(instance.key())
                    && !layout->center.contains(instance.key())
                    && !layout->end.contains(instance.key())) {
                    continue;
                }
                const auto proposedLayout = candidate.bars.constFind(
                    layout.key()
                );
                if (proposedLayout == candidate.bars.cend()
                    || *proposedLayout != *layout) {
                    error = QStringLiteral(
                        "A layout containing a dormant instance must be preserved unchanged"
                    );
                    return false;
                }
            }
        }
    }

    for (auto desired = candidate.components.constBegin();
         desired != candidate.components.constEnd(); ++desired) {
        if (desired->grantedCapabilities.contains(QLatin1StringView(Components::approximateLocationCapability))) {
            // Older, unsupported packages can already have this literal in their
            // ordinary settings. Preserve those inert bytes across unrelated saves.
            const auto previous = state_.components.constFind(desired.key());
            if (previous == state_.components.cend() || previous->packageDigest != desired->packageDigest
                || !previous->grantedCapabilities.contains(QLatin1StringView(Components::approximateLocationCapability))) {
                error = QStringLiteral("Use the shell permission prompt to grant approximate location");
                return false;
            }
        }
        const auto live = catalog_.entries.constFind(desired.key());
        if ((live == catalog_.entries.cend()
             || live->packageDigest != desired->packageDigest)
            && !dormantIds.contains(desired.key())) {
            error = QStringLiteral("New dormant component records are not accepted");
            return false;
        }
    }
    for (auto instance = candidate.instances.constBegin();
         instance != candidate.instances.constEnd(); ++instance) {
        if (!dormantIds.contains(instance->componentId)) {
            continue;
        }
        const auto currentInstance = state_.instances.constFind(instance.key());
        if (currentInstance == state_.instances.cend()) {
            error = QStringLiteral("New dormant component instances are not accepted");
            return false;
        }
    }
    return true;
}

} // namespace HyprShelld
