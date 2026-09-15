#pragma once

#include "idle_process.h"
#include <QDBusMessage>
#include <QTimer>
#include <functional>

namespace HyprShelld {

class IdleLockController final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.IdleLock1")
    Q_PROPERTY(QString SnapshotJson READ snapshotJson)
public:
    explicit IdleLockController(QDBusConnection connection, QObject *parent = nullptr,
        const QString &runtimeRoot = {}, const QString &procRoot = QStringLiteral("/proc"));
    void start();
    QString snapshotJson() const;
public slots:
    Q_SCRIPTABLE void Retry();
signals:
    Q_SCRIPTABLE void SnapshotChanged(const QString &json);
private:
    using Reply = std::function<void(const QDBusMessage &)>;
    void request(const QDBusMessage &message, Reply done);
    void refresh();
    void inspectUnit();
    void inspectOwner();
    void reconcile();
    void control(const QString &method);
    void finish(const QString &status, const QString &message);
    QDBusConnection connection_;
    QTimer timer_;
    QString runtimeRoot_;
    QString procRoot_;
    IdleLockConfig config_;
    QString desiredJson_;
    QString attemptedJson_;
    QString unitPath_;
    QString unitState_;
    QString status_ = QStringLiteral("unavailable");
    QString message_ = QStringLiteral("Waiting for saved automatic-locking settings.");
    qint64 mainPid_ = 0;
    bool started_ = false;
    bool busy_ = false;
    bool retryRequested_ = false;
    bool retryThisCycle_ = false;
    bool targetActive_ = false;
    bool foreignOwner_ = false;
};

} // namespace HyprShelld
