#pragma once

#include <QVariantMap>

namespace HyprShelld::NoteDiff {

// Row text is plain user content. A zero line number means that side has no line.
[[nodiscard]] QVariantMap compare(const QString &previous, const QString &current);

} // namespace HyprShelld::NoteDiff
