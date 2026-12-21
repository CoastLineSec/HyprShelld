#pragma once

#include <QByteArray>
#include <QUrl>

namespace HyprShelld::NoteBackupFile {

[[nodiscard]] QByteArray read(const QUrl &file, QString &error);
[[nodiscard]] QString save(const QUrl &folder, const QByteArray &bytes, QString &error);

} // namespace HyprShelld::NoteBackupFile
