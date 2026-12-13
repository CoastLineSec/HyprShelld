#include "power_battery.h"

#include <utility>

namespace HyprShelld {

PowerBattery::PowerBattery(QObject *parent) : PowerBattery(QDBusConnection::systemBus(), parent) {}

PowerBattery::PowerBattery(QDBusConnection system, QObject *parent) : QObject(parent), device_(std::move(system))
{
    connect(&device_, &DisplayBattery::activeChanged, this, &PowerBattery::activeChanged);
    connect(&device_, &DisplayBattery::batteryChanged, this, &PowerBattery::batteryChanged);
}

} // namespace HyprShelld
