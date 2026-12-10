#pragma once

#include <QString>

namespace HyprShelld {

// An empty result means the entire accuracy area could not be assigned to one
// installed time zone. A representative city is never an automatic fallback.
[[nodiscard]] QString resolveTimeZone(double latitude, double longitude, double accuracyMeters);

} // namespace HyprShelld
