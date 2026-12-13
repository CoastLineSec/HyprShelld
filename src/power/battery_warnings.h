#pragma once

#include "display_battery.h"

#include <QDBusServiceWatcher>

namespace HyprShelld {

class BatteryWarnings final : public QObject {
    Q_OBJECT
public:
    BatteryWarnings(QDBusConnection system, QDBusConnection notifications, QString runtimeFile);
    static QString runtimeFile(const QDBusConnection &session);
    void setEnabled(bool enabled);

private:
    enum class Level { None, Low, Critical };
    void evaluate();
    void setDelivered(Level level);
    void send(Level level, bool ups);

    DisplayBattery device_;
    QDBusConnection notifications_;
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    QString owner_;
    QString file_;
    Level delivered_ = Level::None;
    Level attempted_ = Level::None;
    int retryDelayMs_ = 2000;
    quint64 cycle_ = 0;
    bool charging_ = false;
    bool enabled_ = false;
    bool pending_ = false;
};

} // namespace HyprShelld
