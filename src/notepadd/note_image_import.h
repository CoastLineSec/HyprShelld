#pragma once

#include "note_library.h"

#include <QImage>

#include <optional>

class QMimeData;

namespace HyprShelld::NoteImageImport {

struct Source {
    QList<QUrl> urls;
    QByteArray bytes, mimeType;
    QImage pixels;
};

struct Result {
    QList<NoteLibrary::Image> images;
    QString error;
};

// Clipboard and drop data belong to the GUI thread. Pass only the snapshot to read().
[[nodiscard]] std::optional<Source> fromMime(const QMimeData &data);
[[nodiscard]] Result read(const Source &source);

} // namespace HyprShelld::NoteImageImport
