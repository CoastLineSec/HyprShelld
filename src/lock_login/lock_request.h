#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QTimer>

namespace HyprShelld {

// Observes the fixed user unit. None of these states attests a secure lock.
class LockRequest : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(bool requestPending READ requestPending NOTIFY changed)
    Q_PROPERTY(QString runtimeStatus READ runtimeStatus NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed)

public:
    explicit LockRequest(QDBusConnection connection, QObject *parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool active);
    bool requestPending() const { return pending_; }
    QString runtimeStatus() const { return status_; }
    QString statusText() const;
    QString errorText() const { return error_; }

    Q_INVOKABLE void requestLock();
    Q_INVOKABLE void refresh();

signals:
    void changed();
    // Accepted means systemd accepted the request, not that locking succeeded.
    void requestFinished(bool accepted);

private:
    void unavailable();
    QDBusConnection connection_;
    QTimer poll_;
    QString status_ = QStringLiteral("unavailable");
    QString error_;
    bool active_ = false;
    bool pending_ = false;
    bool refreshing_ = false;
    quint64 generation_ = 0;
};

} // namespace HyprShelld
