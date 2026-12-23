#pragma once

#include <QVariantMap>

namespace HyprShelld::Weather {

QVariantList searchPlaces(const QString &query);
QVariantMap coordinates(double latitude, double longitude);

// Rebuild the place using the local catalog and the same coordinates
// the user chose. A caller cannot supply a different label or time zone.
QVariantMap canonicalPlace(const QVariantMap &place);

} // namespace HyprShelld::Weather
