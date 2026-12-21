#pragma once

#include <QByteArray>
#include <QImage>

namespace HyprShelld::NoteImage {

// Returns preview pixels only. Keep the original MIME part for export.
[[nodiscard]] QImage decode(const QByteArray &bytes, const QByteArray &mimeType);

} // namespace HyprShelld::NoteImage
