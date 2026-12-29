#pragma once

#include <QVariantMap>

namespace HyprShelld::Weather {

QVariantList searchPlaces(const QString &query);
QVariantMap coordinates(double latitude, double longitude);

// Rebuild the place using the local catalog and the same coordinates
// the user chose. A caller cannot supply a different label or time zone.
QVariantMap canonicalPlace(const QVariantMap &place);

// Only for Weather's own saved list and watches derived from that list.
// Previously chosen cities can disappear from the offline catalog.
QVariantMap savedPlace(const QVariantMap &place);

} // namespace HyprShelld::Weather
