#pragma once

#include <QVariantMap>
#include <functional>

namespace HyprShelld::Drives {

// Worker-thread entry point. Local inventory and pause/stop do not contact
// providers. The callbacks are bound to one authorization generation.
QVariantMap syncDrive(const QVariantMap &drive, const QVariantMap &request,
                      const std::function<QVariantMap(const QVariantMap &)> &run,
                      const std::function<bool()> &current);

} // namespace HyprShelld::Drives
