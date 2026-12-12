#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QDeadlineTimer>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <optional>

namespace HyprShelld {

class ComponentPlanController;

class PluginPermissionService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.PluginPermissions1")
public:
    using AreaResult = std::function<void(QString)>;
    struct AreaProvider {
        std::function<bool()> available;
        std::function<void(AreaResult)> locate;
        std::function<void()> cancel;
    };
    enum class Role { Bar, Settings };
    using PeerCheck = std::function<bool(const QString &, Role)>;

    PluginPermissionService(ComponentPlanController *plan, QDBusConnection bus,
                            AreaProvider areaProvider = {}, PeerCheck verifyPeer = {});

    [[nodiscard]] bool isVisibleBar(const QString &owner) const;

public slots:
    Q_SCRIPTABLE void SetDesktopVisible(bool visible);
    Q_SCRIPTABLE QVariantMap Begin(const QString &instanceId, const QString &surfacePlanDigest);
    Q_SCRIPTABLE QVariantMap Respond(const QString &token, const QString &choice);
    Q_SCRIPTABLE QVariantMap Complete(const QString &token);
    Q_SCRIPTABLE void Close(const QString &token);
    Q_SCRIPTABLE QString GetManualArea(const QString &instanceId, const QString &surfacePlanDigest);
    Q_SCRIPTABLE bool SetManualArea(const QString &instanceId, const QString &surfacePlanDigest, const QString &label);
    Q_SCRIPTABLE QString GetDecision(const QString &componentId, const QString &packageDigest);
    Q_SCRIPTABLE bool ResetDecision(const QString &componentId, const QString &packageDigest);
signals:
    void desktopVisibilityChanged();
    Q_SCRIPTABLE void RequestExpired(const QString &token);
    Q_SCRIPTABLE void DecisionChanged(const QString &componentId, const QString &packageDigest);

private:
    struct Request {
        QString owner;
        QString configOwner;
        QString component;
        QString digest;
        QString instance;
        QString planDigest;
        quint64 revision;
        QString token;
        QString decision;
        bool ready;
        QDeadlineTimer deadline;
        std::optional<QDBusMessage> delivery;
    };

    QDBusMessage manualAreaCall(const QString &instanceId, const QString &planDigest,
                                const std::optional<QString> &label);
    QString sender(Role role);
    bool isTrustedPeer(const QString &owner, Role role) const;
    QString configOwner() const;
    QString readDecision(const QString &owner, const QString &component,
                         const QString &digest, const Request *active = nullptr) const;
    bool writeDecision(const QString &owner, const QString &component, const QString &digest,
                       const QString &expected, const QString &decision, const Request *active = nullptr) const;
    bool current(const Request &request) const;
    bool ownsRequest(const QString &owner, const QString &token);
    void finish(const QVariantMap &result = {});
    void invalidate();
    void deliver(const QString &token, const QString &area);

    ComponentPlanController *plan_;
    QDBusConnection bus_;
    AreaProvider provider_;
    PeerCheck verifyPeer_;
    QDBusServiceWatcher watcher_;
    QTimer expiry_;
    QString visibleOwner_;
    std::optional<Request> request_;
};

} // namespace HyprShelld
