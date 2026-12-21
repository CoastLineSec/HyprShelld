#pragma once

#include "note_library.h"

namespace HyprShelld::NoteBackupArchive {

constexpr int maxNotes = 10000;
constexpr int maxFolders = 10000;
constexpr int maxPictures = 10000;
constexpr qsizetype maxArchiveBytes = 256 * 1024 * 1024;
constexpr qsizetype maxManifestBytes = 16 * 1024 * 1024;

struct Record {
    QString id, title, text, folder;
    QStringList tags;
    qint64 updated = 0;
    bool pinned = false;
    QList<NoteLibrary::Image> images;
    QByteArray original;
    int originalImages = -1;
};

struct Backup {
    QStringList folders;
    QList<Record> notes;
};

QByteArray encode(const Backup &backup, QString &error);
std::optional<Backup> decode(const QByteArray &bytes, QString &error);

} // namespace HyprShelld::NoteBackupArchive
