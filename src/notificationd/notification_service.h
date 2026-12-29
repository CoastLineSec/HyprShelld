#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusServiceWatcher>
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
    NotificationService(const QDBusConnection &bus, const QDBusConnection &configBus, bool shellOnly);
    bool isRenderer(const QString &sender) const;
    bool invokeAction(quint32 id, const QString &token, quint32 index);
    enum class LockQuery { Capabilities, Preview };
    void answerLockQuery(const QDBusMessage &call, LockQuery query);
    void watchRenderer();
    void watchApplicationProvider();
    void sendSnapshot(const QString &subscription, const QString &renderer);
    bool dismiss(quint32 id);
    bool finishBanner(quint32 id, const QString &version, bool dismissNotice);
    void setHistoryEnabled(bool enabled);
    void clearHistory();

public Q_SLOTS:
    Q_SCRIPTABLE QStringList GetCapabilities();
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

private Q_SLOTS:
    void claimApplicationName();
    void focusChanged(const QDBusMessage &message);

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
        quint64 delivery = 0;
        QString sender;
        QStringList actions;
        QString token;
        QString version;
        bool critical = false;
        bool application = false;
    };
    struct ExpiredNotification {
        quint32 id;
        Text text;
    };
    enum class CloseReason : quint32 { Expired = 1, Dismissed = 2, ClosedByRequest = 3 };

    bool applicationCall() const;
    bool makeRoom(bool application);
    QStringList lockPreview() const;
    void setRenderer(const QString &owner);
    void watchActionSenders(const QString &newApplication = {});
    void senderExited(const QString &sender);
    void watchFocus();
    void setClockOwner(const QString &owner);
    void readFocus();
    void setQuiet(bool enabled);
    bool close(quint32 id, CloseReason reason);
    void sendToRenderer(const QString &member, const QVariantList &arguments) const;
    void sendItem(const QString &member, quint32 id) const;
    void retainExpired(quint32 id, const Text &text);
    void sendHistoryItem(const ExpiredNotification &item) const;
    QDBusConnection bus_;
    QDBusConnection configBus_;
    QDBusConnection appBus_;
    QTimer *activationRecheck_ = nullptr;
    QTimer *claimDelay_ = nullptr;
    bool shellOnly_;
    QDBusServiceWatcher actionSenders_;
    QHash<quint32, Notification> active_;
    QList<quint32> creationOrder_;
    QList<ExpiredNotification> history_;
    bool historyEnabled_ = false;
    quint32 lastId_ = 0;
    quint64 delivery_ = 0;
    quint32 bannerId_ = 0;
    QString rendererOwner_;
    QString clockOwner_;
    quint64 focusGeneration_ = 0;
    bool quiet_ = false;
    bool bannerExempt_ = false;
};

// A separate object keeps renderer controls off the freedesktop interface.
class NotificationCenterControl final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.NotificationCenter1")
public:
    explicit NotificationCenterControl(NotificationService &service) : service_(service) {}

public Q_SLOTS:
    Q_SCRIPTABLE void Dismiss(quint32 id);
    Q_SCRIPTABLE void DismissVersion(quint32 id, const QString &version);
    Q_SCRIPTABLE void ReleaseBanner(quint32 id, const QString &version);
    Q_SCRIPTABLE void InvokeAction(quint32 id, const QString &token, quint32 index);
    Q_SCRIPTABLE void ClearHistory();
    Q_SCRIPTABLE QStringList GetLockPreview();
    Q_SCRIPTABLE void RequestSnapshot(const QString &subscription);

private:
    bool authorizedRenderer();
    NotificationService &service_;
};

} // namespace HyprShelld
