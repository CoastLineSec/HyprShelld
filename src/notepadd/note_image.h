#pragma once

#include <QByteArray>
#include <QImage>

namespace HyprShelld::NoteImage {

// Returns preview pixels only. Keep the original MIME part for export.
[[nodiscard]] QImage decode(const QByteArray &bytes, const QByteArray &mimeType);

// Decode on demand for the picture viewer and clipboard, at the oriented source size.
[[nodiscard]] QImage decodeFull(const QByteArray &bytes, const QByteArray &mimeType);

} // namespace HyprShelld::NoteImage
