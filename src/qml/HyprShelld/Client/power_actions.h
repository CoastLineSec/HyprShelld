#pragma once

#include "lock_login/lock_request.h"

#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class PowerActions : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QVariantMap unavailableReasons READ unavailableReasons NOTIFY changed FINAL)
    Q_PROPERTY(bool hibernateSupported READ hibernateSupported NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)

public:
    explicit PowerActions(QObject *parent = nullptr);
    PowerActions(QDBusConnection system, QDBusConnection session, QString hyprshutdown,
        QString systemdRun, QObject *parent = nullptr);
    bool active() const { return active_; }
    bool busy() const { return !pendingAction_.isEmpty(); }
    QVariantMap unavailableReasons() const { return reasons_; }
    bool hibernateSupported() const { return hibernateSupported_; }
    QString errorText() const { return error_; }
    void setActive(bool active);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void request(const QString &action);

signals:
    void changed();
    void finished(const QString &action, bool accepted);

private:
    void inspect(const QString &action);
    void dispatch(const QString &action, bool lockBeforeSleep, const QString &permission);
    void complete(const QString &error);
    QDBusConnection system_;
    QDBusConnection session_;
    LockRequest lock_;
    QString hyprshutdown_;
    QString systemdRun_;
    QTimer poll_;
    QVariantMap reasons_;
    QString pendingAction_;
    QString error_;
    quint64 generation_ = 0;
    bool hibernateSupported_ = false;
    bool active_ = false;
    bool inspecting_ = false;
    bool dispatched_ = false;
};

} // namespace HyprShelld
