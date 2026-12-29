#pragma once

#include "note_library.h"

namespace HyprShelld::NoteVersions {

struct Limits {
    bool enabled = true;
    int days = 30, mib = 128, count = 100;
    bool operator==(const Limits &) const = default;
};

struct Snapshot {
    QString title, text;
    QList<NoteLibrary::Image> images;
};

// The caller owns the transaction so a checkpoint and the edit replacing
// it either both commit or both roll back.
bool migrate(sqlite3 *db);
std::optional<Limits> limits(sqlite3 *db);
bool configure(sqlite3 *db, const Limits &settings);
bool prune(sqlite3 *db);
std::optional<qsizetype> typingContinuation(sqlite3 *db, const NoteLibrary::Note &edit, qsizetype removed);
bool capture(sqlite3 *db, const QString &id, const QString &revision);
std::optional<Snapshot> read(sqlite3 *db, const QString &id, const QString &revision);
std::optional<QVariantList> list(sqlite3 *db, const QString &id);
qint64 usage(sqlite3 *db);

} // namespace HyprShelld::NoteVersions
