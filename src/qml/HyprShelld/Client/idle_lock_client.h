#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class IdleLockClient final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool requestPending READ requestPending NOTIFY changed)
    Q_PROPERTY(QString runtimeStatus READ runtimeStatus NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed)
public:
    explicit IdleLockClient(QObject *parent = nullptr);
    IdleLockClient(QDBusConnection connection, QObject *parent);
    bool active() const { return active_; }
    void setActive(bool value);
    bool available() const { return available_; }
    bool requestPending() const { return pending_; }
    QString runtimeStatus() const { return status_; }
    QString statusText() const { return text_; }
    QString errorText() const { return error_; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void retry();
signals:
    void changed();
private slots:
    void snapshotChanged(const QString &json);
private:
    void unavailable();
    QDBusConnection connection_;
    QTimer timer_;
    bool active_ = false;
    bool available_ = false;
    bool refreshing_ = false;
    bool pending_ = false;
    quint64 generation_ = 0;
    quint64 serial_ = 0;
    QString status_ = QStringLiteral("shell-stopped");
    QString text_ = QStringLiteral("Automatic-locking runtime is unavailable. Saving preferences does not start the shell.");
    QString error_;
};

} // namespace HyprShelld
