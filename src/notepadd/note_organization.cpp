#include "note_organization.h"

#include "note_storage.h"

#include <QMap>

namespace HyprShelld::NoteOrganization {
using namespace NoteStorage;

bool migrate(sqlite3 *db)
{
    // Labels follow the stable note ID. Keep the folder spelling on the
    // note too, since detach removes the account before retaining its notes.
    return db && sqlite3_exec(db, R"SQL(
        CREATE TABLE note_folders(
            collection TEXT NOT NULL, key TEXT NOT NULL, name TEXT NOT NULL,
            PRIMARY KEY(collection,key)
        ) STRICT;
        CREATE TABLE note_labels(
            note TEXT PRIMARY KEY REFERENCES notes(id) ON DELETE CASCADE,
            folder_key TEXT NOT NULL, folder TEXT NOT NULL, tags TEXT NOT NULL, version TEXT NOT NULL
        ) STRICT;
        CREATE TRIGGER note_folder_cleanup AFTER DELETE ON collections
        BEGIN
            DELETE FROM note_folders WHERE collection=OLD.id;
        END;
        CREATE TRIGGER note_folder_retention AFTER UPDATE OF collection ON notes
        WHEN OLD.collection<>NEW.collection
        BEGIN
            INSERT OR IGNORE INTO note_folders(collection,key,name)
                SELECT NEW.collection,folder_key,folder FROM note_labels WHERE note=NEW.id AND folder!='';
        END;
    )SQL", nullptr, nullptr, nullptr) == SQLITE_OK;
}

namespace {
QString key(const QString &name)
{
    return name.toCaseFolded().normalized(QString::NormalizationForm_C);
}

QString clean(const QString &input, bool tag)
{
    if (!input.isValidUtf16() || input.contains(u','))
        return {};
    for (const auto ch : input) {
        if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
            return {};
    }
    auto name = input.trimmed().normalized(QString::NormalizationForm_C);
    if (tag && name.startsWith(u'#'))
        name = name.mid(1).trimmed();
    if (name.size() > 48 || name == "*" || (tag && name.startsWith(u'#')))
        return {};
    return name;
}

QString invalid()
{
    return NoteLibrary::tr("Use 1 to 48 characters for each folder or tag. Avoid commas, line breaks and the name *.");
}

QString stale()
{
    return NoteLibrary::tr("The note, folder or tags changed elsewhere. Refresh your notes and try again.");
}

int findName(const QStringList &names, const QString &name)
{
    const auto wanted = key(name);
    for (int i = 0; i < names.size(); ++i)
        if (key(names[i]) == wanted)
            return i;
    return -1;
}

std::optional<Catalog> readCatalog(sqlite3 *db, const QString &collection, bool includeDeleting)
{
    // A single snapshot, with empty folders first. Reuse an existing local
    // spelling if retained account notes differ only in case.
    Statement rows(db, R"SQL(
        SELECT NULL,name,'','' FROM note_folders WHERE collection=?1
        UNION ALL
        SELECT l.note,l.folder,l.tags,l.version FROM note_labels l JOIN notes n ON n.id=l.note
            WHERE n.collection=?1 AND n.deleted_at=0 AND (?2 OR n.state!='deleting')
        ORDER BY 1
    )SQL");
    if (!rows.bind(1, collection) || sqlite3_bind_int(rows.sql, 2, includeDeleting) != SQLITE_OK)
        return {};
    Catalog result;
    QMap<QString, QString> folders, tags;
    int status;
    while ((status = sqlite3_step(rows.sql)) == SQLITE_ROW) {
        const auto folder = rows.text(1);
        if (sqlite3_column_type(rows.sql, 0) == SQLITE_NULL) {
            folders.insert(key(folder), folder);
            continue;
        }
        Labels labels{folders.value(key(folder)), {}, rows.text(3)};
        if ((!folder.isEmpty() && labels.folder.isEmpty()) || labels.version.isEmpty())
            return {};
        // Commas are excluded from names, so this preserves the user's tag order.
        for (const auto &name : rows.text(2).split(u',', Qt::SkipEmptyParts)) {
            auto &canonical = tags[key(name)];
            if (canonical.isEmpty())
                canonical = name;
            labels.tags.append(canonical);
        }
        result.byNote.insert(rows.text(0), std::move(labels));
    }
    if (status != SQLITE_DONE)
        return {};
    result.folders = folders.values();
    result.tags = tags.values();
    return result;
}

bool createFolder(sqlite3 *db, const QString &collection, const QString &name)
{
    return Statement(db, "INSERT INTO note_folders(collection,key,name) VALUES(?,?,?)")
        .run({collection, key(name), name}) && sqlite3_changes(db) == 1;
}

bool save(sqlite3 *db, const QString &id, const Labels &labels)
{
    // Retain a version even when clearing all labels. A stale editor that
    // originally saw an unfiled note must not overwrite subsequent changes.
    Statement write(db, "INSERT INTO note_labels(note,folder_key,folder,tags,version) VALUES(?,?,?,?,?)"
                        " ON CONFLICT(note) DO UPDATE SET folder_key=excluded.folder_key,folder=excluded.folder,"
                        " tags=excluded.tags,version=excluded.version");
    return write.run({id, key(labels.folder), labels.folder, labels.tags.join(u','), newId()})
        && sqlite3_changes(db) == 1;
}

QString apply(sqlite3 *db, const QString &noteId, const QString *expectedCollection, const QString &version,
              const QString &folder, const QStringList &tags)
{
    Statement note(db, "SELECT collection FROM notes WHERE id=? AND deleted_at=0 AND state!='deleting'");
    if (!note.bind(1, noteId))
        return unavailable();
    const int status = sqlite3_step(note.sql);
    if (status != SQLITE_ROW)
        return status == SQLITE_DONE ? stale() : unavailable();
    const auto collection = note.text(0);
    // A newly inserted note inherits only existing filters. An explicit
    // assignment can also create a folder or tag in the current collection.
    const bool inheriting = !expectedCollection;
    if (!inheriting && *expectedCollection != collection)
        return stale();
    const auto catalog = load(db, collection);
    if (!catalog)
        return unavailable();
    const auto current = catalog->byNote.value(noteId);
    if (current.version != version)
        return stale();

    Labels next;
    if (!folder.isEmpty()) {
        const auto name = clean(folder, false);
        if (name.isEmpty())
            return invalid();
        const int index = findName(catalog->folders, name);
        if (index < 0 && inheriting)
            return stale();
        if (index < 0 && !createFolder(db, collection, name))
            return unavailable();
        next.folder = catalog->folders.value(index, name);
    }
    for (const auto &input : tags) {
        const auto name = clean(input, true);
        if (name.isEmpty())
            return invalid();
        if (findName(next.tags, name) >= 0)
            continue;
        if (next.tags.size() == 16)
            return NoteLibrary::tr("Choose up to 16 tags per note.");
        const int index = findName(catalog->tags, name);
        if (index < 0 && inheriting)
            return stale();
        next.tags.append(catalog->tags.value(index, name));
    }
    if (next.folder == current.folder && next.tags == current.tags)
        return {};
    return save(db, noteId, next) ? QString{} : unavailable();
}
} // namespace

std::optional<Catalog> load(sqlite3 *db, const QString &collection)
{
    return readCatalog(db, collection, false);
}

QString inherit(sqlite3 *db, const QString &noteId, const QString &folder, const QString &tag)
{
    if (!db || sqlite3_get_autocommit(db))
        return unavailable();
    if ((folder.isEmpty() || folder == "*") && tag.isEmpty())
        return {};
    return apply(db, noteId, nullptr, {}, folder == "*" ? QString{} : folder,
                 tag.isEmpty() ? QStringList{} : QStringList{tag});
}

QString assign(sqlite3 *db, const QString &collection, const QString &noteId, const QString &version,
               const QString &folder, const QStringList &tags)
{
    Transaction transaction(db);
    if (!transaction)
        return unavailable();
    const auto error = apply(db, noteId, &collection, version, folder, tags);
    if (!error.isEmpty())
        return error;
    return transaction.commit() ? QString{} : unavailable();
}

QString changeLabel(sqlite3 *db, const QString &collection, bool tag, const QString &oldName,
                    const QString &newName)
{
    const auto from = clean(oldName, tag);
    const auto to = clean(newName, tag);
    if ((!oldName.isEmpty() && from.isEmpty()) || (!newName.isEmpty() && to.isEmpty())
        || (from.isEmpty() && (tag || to.isEmpty())))
        return invalid();
    Transaction transaction(db);
    if (!transaction)
        return unavailable();
    if (!collection.isEmpty()) {
        Statement account(db, "SELECT 1 FROM collections WHERE id=?");
        if (!account.bind(1, collection) || sqlite3_step(account.sql) != SQLITE_ROW)
            return stale();
    }
    // Include pending deletions in renames so a restored note cannot revive
    // a removed label if the provider refuses the deletion.
    auto catalog = readCatalog(db, collection, true);
    if (!catalog)
        return unavailable();
    const auto &names = tag ? catalog->tags : catalog->folders;
    const int source = findName(names, from);
    if (!from.isEmpty() && source < 0)
        return stale();
    const int target = findName(names, to);
    if (target >= 0 && target != source)
        return NoteLibrary::tr("That name is already in use.");
    if (source >= 0 && names[source] == to)
        return {};
    if (!tag) {
        if (source >= 0) {
            Statement remove(db, "DELETE FROM note_folders WHERE collection=? AND key=?");
            if (!remove.run({collection, key(from)}) || sqlite3_changes(db) != 1)
                return unavailable();
        }
        if (!to.isEmpty() && !createFolder(db, collection, to))
            return unavailable();
    }
    if (source >= 0) {
        for (auto [id, labels] : catalog->byNote.asKeyValueRange()) {
            if (tag) {
                const int index = labels.tags.indexOf(names[source]);
                if (index < 0)
                    continue;
                if (to.isEmpty())
                    labels.tags.removeAt(index);
                else
                    labels.tags[index] = to;
            } else {
                if (labels.folder != names[source])
                    continue;
                labels.folder = to;
            }
            if (!save(db, id, labels))
                return unavailable();
        }
    }
    return transaction.commit() ? QString{} : unavailable();
}
} // namespace HyprShelld::NoteOrganization
