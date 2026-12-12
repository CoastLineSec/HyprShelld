#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QTimer>

namespace HyprShelld {

class SessionLockState;

// An accepted sleep request outlives the menu, which closes as soon as the desktop locks.
class SleepTransition final : public QObject {
    Q_OBJECT
public:
    SleepTransition(QDBusConnection system, QDBusConnection session, QObject *parent);
    bool reserve();
    void start(bool hibernate, bool lockBeforeSleep);
    void finish(const QString &error);

signals:
    void finished(const QString &error);

private:
    void observeLock();
    void submit();

    QDBusConnection system_;
    QDBusConnection session_;
    SessionLockState *observer_ = nullptr;
    QTimer deadline_;
    bool hibernate_ = false;
    bool lockRequested_ = false;
    bool submitting_ = false;
    bool done_ = false;
};

} // namespace HyprShelld
