#pragma once

#include "component_store.h"

#include <QByteArray>
#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>
#include <optional>

namespace HyprShelld {

class ComponentConfigService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.ComponentConfig1")
    Q_PROPERTY(bool Available READ available)
    Q_PROPERTY(bool CatalogAvailable READ catalogAvailable)
    Q_PROPERTY(qulonglong Revision READ revision)
    Q_PROPERTY(QString CatalogDigest READ catalogDigest)
    Q_PROPERTY(QString LoadState READ loadState)

public:
    using CoordinatorPeerCheck = std::function<bool(const QDBusConnection &, const QString &)>;
    ComponentConfigService(
        ComponentStore store,
        QDBusConnection connection,
        std::optional<LegacyWorkspaceSettings> legacyWorkspaceSettings =
            std::nullopt,
        QObject *parent = nullptr,
        CoordinatorPeerCheck coordinatorPeerCheck = {}
    );

    [[nodiscard]] bool available() const;
    [[nodiscard]] bool catalogAvailable() const;
    [[nodiscard]] qulonglong revision() const;
    [[nodiscard]] QString catalogDigest() const;
    [[nodiscard]] QString loadState() const;

    void applyCatalog(Components::ConfigurationCatalog catalog);
    void setCatalogUnavailable();

signals:
    void authoritativeSnapshotEstablished();

public slots:
    QByteArray GetSnapshot(
        qulonglong &revision,
        QString &catalogDigest
    ) const;
    QString GetPluginDecision(const QString &componentId, const QString &digest, const QString &operation) const;
    QString GetActivePluginDecision(const QString &componentId, const QString &digest, const QString &operation,
                                    const QString &instanceId, qulonglong expectedConfigurationRevision) const;
    bool SetPluginDecision(const QString &componentId, const QString &digest, const QString &operation,
                           const QString &expectedDecision, const QString &decision,
                           const QString &instanceId, qulonglong expectedConfigurationRevision);
    QString GetManualArea(const QString &id, const QString &digest, const QString &instanceId, qulonglong revision) const;
    bool SetManualArea(const QString &id, const QString &digest, const QString &instanceId, qulonglong revision, const QString &label);
    bool ClearPackageActivation(const QString &componentId,
                                const QString &matchingDesiredDigest,
                                const QString &expectedCatalogDigest);
    qulonglong ReplaceSnapshot(
        qulonglong expectedRevision,
        const QString &expectedCatalogDigest,
        const QByteArray &candidateSnapshot
    );

private:
    bool callerOwnsService(const QString &serviceName) const;
    bool acceptsPlugin(const QString &componentId, const QString &digest, const QString &operation) const;
    bool acceptsPluginInstance(const QString &componentId, const QString &digest, const QString &instanceId,
                               qulonglong expectedConfigurationRevision) const;
    void reportError(const QString &name, const QString &message) const;
    void resumeScheduledApplications(bool mail = true, bool contacts = true);
    void publishProperties(const QVariantMap &changed) const;
    [[nodiscard]] bool preservesProtectedState(
        const Components::ComponentConfiguration &candidate,
        QString &error
    ) const;

    ComponentStore store_;
    Components::ComponentConfiguration state_;
    Components::ConfigurationCatalog catalog_;
    QDBusConnection connection_;
    CoordinatorPeerCheck coordinatorPeerCheck_;
    QString catalogDigest_;
    QString loadState_ = QStringLiteral("unavailable");
    bool available_ = false;
    bool writable_ = false;
    bool catalogAvailable_ = false;
    bool loadedOnce_ = false;
    std::optional<LegacyWorkspaceSettings> legacyWorkspaceSettings_;
};

} // namespace HyprShelld
