#pragma once

#include "power/display_battery.h"

#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class PowerBattery : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY batteryChanged FINAL)

public:
    explicit PowerBattery(QObject *parent = nullptr);
    PowerBattery(QDBusConnection system, QObject *parent = nullptr);
    bool active() const { return device_.active(); }
    void setActive(bool active) { device_.setActive(active); }
    QVariantMap battery() const { return device_.battery(); }

signals:
    void activeChanged();
    void batteryChanged();

private:
    DisplayBattery device_;
};

} // namespace HyprShelld
