#pragma once

#include <QByteArray>
#include <QVariantMap>

namespace HyprShelld {

[[nodiscard]] QVariantMap calendarPreview(const QByteArray &bytes);
// A personal copy for the Calendar editor. An empty draft leaves the preview available.
[[nodiscard]] QVariantMap calendarMailDraft(const QByteArray &bytes);
[[nodiscard]] QVariantMap calendarMailChange(const QByteArray &bytes);

} // namespace HyprShelld
