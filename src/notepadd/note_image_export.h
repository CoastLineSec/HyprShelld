#pragma once

#include "note_library.h"

namespace HyprShelld::NoteImageExport {

struct Result {
    QString folderName;
    QString error;
};

[[nodiscard]] Result saveAll(const QUrl &parent, const QList<NoteLibrary::Image> &images);

} // namespace HyprShelld::NoteImageExport
