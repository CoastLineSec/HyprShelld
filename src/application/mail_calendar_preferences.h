#pragma once

#include <QVariantMap>

namespace HyprShelld {

// Only the local agenda helper may perform an unattended addition. A
// connected destination is a preselection in the interactive editor.
QVariantMap mailCalendarPreferences();
bool saveMailCalendarPreferences(const QVariantMap &preferences);
bool automaticMailCalendarAllowed();

} // namespace HyprShelld
