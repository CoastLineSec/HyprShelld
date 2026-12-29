#pragma once

#include "display_battery.h"

#include <QDBusServiceWatcher>

#include <functional>

namespace HyprShelld {

class BatteryWarnings final : public QObject {
    Q_OBJECT
public:
    // A supplied broker uses its public endpoint only. The session bus
    // additionally supports the verified shell service.
    using VerifyOwner = std::function<bool(const QString &)>;
    BatteryWarnings(QDBusConnection system, QDBusConnection notifications, QString runtimeFile,
                    VerifyOwner shellOwner = {});
    static QString runtimeFile(const QDBusConnection &session);
    void setEnabled(bool enabled);

private:
    enum class Level { None, Low, Critical };
    enum class Route { Desktop, Shell, ShellFallback };
    void evaluate(Level fallback = Level::None);
    void retryLater(Level level);
    void closeWarning();
    void setDelivered(Level level);
    void send(Level level, bool ups, Route route);

    DisplayBattery device_;
    QDBusConnection notifications_;
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    VerifyOwner verify_;
    QString publicOwner_;
    QString privateOwner_;
    QString openOwner_;
    quint32 openId_ = 0;
    QString uncertainOwner_;
    QString file_;
    Level delivered_ = Level::None;
    Level uncertain_ = Level::None;
    Level retryLevel_ = Level::None;
    int retryDelayMs_ = 2000;
    quint64 cycle_ = 0;
    bool charging_ = false;
    bool enabled_ = false;
    bool pending_ = false;
};

} // namespace HyprShelld
