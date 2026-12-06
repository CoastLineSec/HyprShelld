#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

class QTimer;

namespace HyprShelld {

class NotificationService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    explicit NotificationService(const QDBusConnection &bus) : bus_(bus) {}
    void watchRenderer();
    void sendSnapshot(const QString &subscription, const QString &renderer);
    bool dismiss(quint32 id);
    void setHistoryEnabled(bool enabled);
    void clearHistory();

public Q_SLOTS:
    Q_SCRIPTABLE QStringList GetCapabilities() const;
    Q_SCRIPTABLE void GetServerInformation(QString &name, QString &vendor, QString &version,
                                           QString &spec_version) const;
    Q_SCRIPTABLE quint32 Notify(const QString &app_name, quint32 replaces_id, const QString &app_icon,
                                const QString &summary, const QString &body, const QStringList &actions,
                                const QVariantMap &hints, int expire_timeout);
    Q_SCRIPTABLE void CloseNotification(quint32 id);

Q_SIGNALS:
    Q_SCRIPTABLE void NotificationClosed(quint32 id, quint32 reason);
    Q_SCRIPTABLE void ActionInvoked(quint32 id, const QString &action_key);
    Q_SCRIPTABLE void ActivationToken(quint32 id, const QString &activation_token);

private:
    struct Text {
        QString appName;
        QString summary;
        QString body;
    };
    struct Notification {
        Text text;
        QTimer *timer;
        bool eligibleForHistory = false;
    };
    struct ExpiredNotification {
        quint32 id;
        Text text;
    };
    enum class CloseReason : quint32 { Expired = 1, Dismissed = 2, ClosedByRequest = 3 };

    bool close(quint32 id, CloseReason reason);
    void sendToRenderer(const QString &member, const QVariantList &arguments) const;
    void sendItem(const QString &member, quint32 id) const;
    void retainExpired(quint32 id, const Text &text);
    void sendHistoryItem(const ExpiredNotification &item) const;
    QDBusConnection bus_;
    QHash<quint32, Notification> active_;
    QList<quint32> creationOrder_;
    QList<ExpiredNotification> history_;
    bool historyEnabled_ = false;
    quint32 lastId_ = 0;
    quint32 bannerId_ = 0;
    QString rendererOwner_;
};

// A separate object keeps renderer controls off the freedesktop interface.
class NotificationCenterControl final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.NotificationCenter1")
public:
    explicit NotificationCenterControl(NotificationService &service) : service_(service) {}

public Q_SLOTS:
    Q_SCRIPTABLE void Dismiss(quint32 id);
    Q_SCRIPTABLE void ClearHistory();
    Q_SCRIPTABLE void RequestSnapshot(const QString &subscription);

private:
    bool authorizedRenderer();
    NotificationService &service_;
};

} // namespace HyprShelld
