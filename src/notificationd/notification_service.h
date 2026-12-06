#pragma once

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
    void watchRenderer(const QDBusConnection &bus);

public Q_SLOTS:
    Q_SCRIPTABLE QStringList GetCapabilities() const;
    Q_SCRIPTABLE void GetServerInformation(QString &name, QString &vendor, QString &version,
                                           QString &spec_version) const;
    Q_SCRIPTABLE quint32 Notify(const QString &app_name, quint32 replaces_id, const QString &app_icon,
                                const QString &summary, const QString &body, const QStringList &actions,
                                const QVariantMap &hints, int expire_timeout);
    Q_SCRIPTABLE void CloseNotification(quint32 id);

Q_SIGNALS:
    void bannerChanged();
    Q_SCRIPTABLE void NotificationClosed(quint32 id, quint32 reason);
    Q_SCRIPTABLE void ActionInvoked(quint32 id, const QString &action_key);
    Q_SCRIPTABLE void ActivationToken(quint32 id, const QString &activation_token);

private:
    struct Notification {
        QString appName;
        QString summary;
        QString body;
        QTimer *timer;
    };
    enum class CloseReason : quint32 { Expired = 1, ClosedByRequest = 3 };

    bool close(quint32 id, CloseReason reason);
    QHash<quint32, Notification> active_;
    quint32 lastId_ = 0;
    quint32 bannerId_ = 0;
    QString rendererOwner_;
};

} // namespace HyprShelld
