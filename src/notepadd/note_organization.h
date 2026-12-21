#pragma once

#include <QHash>
#include <QStringList>

#include <optional>

struct sqlite3;

namespace HyprShelld::NoteOrganization {
struct Labels {
    QString folder;
    QStringList tags;
    QString version;
};

struct Catalog {
    QHash<QString, Labels> byNote;
    QStringList folders, tags;
};

bool migrate(sqlite3 *db);
QString key(const QString &name);
QString clean(const QString &input, bool tag);
std::optional<Catalog> load(sqlite3 *db, const QString &collection);
QString assign(sqlite3 *db, const QString &collection, const QString &noteId, const QString &version,
               const QString &folder, const QStringList &tags);
QString changeLabel(sqlite3 *db, const QString &collection, bool tag, const QString &oldName,
                    const QString &newName);
// Called inside the new note's transaction.
QString inherit(sqlite3 *db, const QString &noteId, const QString &folder, const QString &tag);
} // namespace HyprShelld::NoteOrganization
