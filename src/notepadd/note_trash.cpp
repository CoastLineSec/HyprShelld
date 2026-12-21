#include "note_library.h"

#include "note_storage.h"

#include <QDateTime>

#include <algorithm>
#include <limits>

namespace HyprShelld {
using namespace NoteStorage;

namespace {
constexpr qint64 retention = 30LL * 24 * 60 * 60 * 1000;

// Read only the sidebar metadata. Keep the saved spelling even if the
// original folder has since been removed from the active collection.
std::optional<QVariantList> loadDeleted(sqlite3 *db, qint64 now)
{
    Statement rows(db, R"SQL(
        SELECT n.id,n.revision,n.title,n.preview,n.pinned,n.deleted_at,l.folder,l.tags,
               (SELECT count(*) FROM note_images WHERE note=n.id)
               + coalesce((SELECT images FROM note_originals WHERE id=n.id),0)
        FROM notes n LEFT JOIN note_labels l ON l.note=n.id
        WHERE n.deleted_at>0 AND n.collection=''
        ORDER BY n.deleted_at DESC,n.rowid DESC
    )SQL");
    if (!rows.sql)
        return {};
    QVariantList result;
    int status;
    bool expired = false;
    while ((status = sqlite3_step(rows.sql)) == SQLITE_ROW) {
        const auto deleted = sqlite3_column_int64(rows.sql, 5);
        if (deleted <= now - retention) {
            expired = true;
            continue;
        }
        if (deleted > std::numeric_limits<qint64>::max() - retention)
            return {};
        result.append(QVariantMap{
            {"noteId", rows.text(0)}, {"revision", rows.text(1)}, {"title", rows.text(2)},
            {"preview", rows.text(3)}, {"pinned", sqlite3_column_int(rows.sql, 4) != 0},
            {"deletedAt", deleted}, {"expiresAt", deleted + retention},
            {"folderName", rows.text(6)}, {"noteTags", rows.text(7).split(u',', Qt::SkipEmptyParts)},
            {"pictureCount", sqlite3_column_int(rows.sql, 8)}
        });
    }
    if (status != SQLITE_DONE)
        return {};
    // Recheck the cutoff in the write itself. Another session may have
    // restored a note since the SELECT. Foreign keys remove its dependent data.
    if (expired) {
        Statement purge(db, "DELETE FROM notes WHERE collection='' AND deleted_at>0 AND deleted_at<=?");
        if (!purge.sql || sqlite3_bind_int64(purge.sql, 1, now - retention) != SQLITE_OK
            || sqlite3_step(purge.sql) != SQLITE_DONE)
            return {};
    }
    return result;
}
} // namespace

bool NoteLibrary::refreshDeleted()
{
    if (!db_)
        return fail(unavailable());
    const auto refreshError = tr("Could not refresh Recently Deleted. Check storage and try again.");
    auto entries = loadDeleted(db_, QDateTime::currentMSecsSinceEpoch());
    if (!entries) {
        expiry_.start(60000);
        return fail(refreshError);
    }
    if (error_ == refreshError)
        clearError();
    if (entries->isEmpty()) {
        expiry_.stop();
    } else {
        const auto next = entries->last().toMap().value("expiresAt").toLongLong();
        // Recheck wall time after at most an hour, even if the clock changes.
        const auto delay = std::clamp<qint64>(next - QDateTime::currentMSecsSinceEpoch(), 1, 3600000);
        expiry_.start(static_cast<int>(delay));
    }
    if (deleted_ != *entries) {
        deleted_ = std::move(*entries);
        emit recentlyDeletedChanged();
    }
    return true;
}

bool NoteLibrary::moveToTrash(const Note &note)
{
    Statement move(db_, "UPDATE notes SET deleted_at=?,revision=? WHERE id=? AND revision=?"
                        " AND collection='' AND state='' AND remote='' AND readonly=0 AND deleted_at=0");
    if (!move.sql || sqlite3_bind_int64(move.sql, 1, QDateTime::currentMSecsSinceEpoch()) != SQLITE_OK
        || !move.bind(2, newId()) || !move.bind(3, note.id) || !move.bind(4, note.revision)
        || sqlite3_step(move.sql) != SQLITE_DONE)
        return fail(unavailable());
    if (sqlite3_changes(db_) != 1)
        return fail(conflict());
    clearError();
    removeRowForNote(note.id);
    refreshDeleted();
    return true;
}

bool NoteLibrary::restoreNote(const QString &id, const QString &revision)
{
    return changeDeleted(id, revision, true);
}

bool NoteLibrary::deleteForever(const QString &id, const QString &revision)
{
    return changeDeleted(id, revision, false);
}

bool NoteLibrary::changeDeleted(const QString &id, const QString &revision, bool restore)
{
    // Match the exact deletion the user saw. Restoring and deleting the
    // same note again makes any earlier confirmation stale.
    Statement change(db_, restore
        ? "UPDATE notes SET deleted_at=0,revision=?4 WHERE id=?1 AND revision=?2"
          " AND collection='' AND deleted_at>0 AND deleted_at>?3"
        : "DELETE FROM notes WHERE id=?1 AND revision=?2 AND collection='' AND deleted_at>0 AND deleted_at>?3");
    if (!change.bind(1, id) || !change.bind(2, revision)
        || sqlite3_bind_int64(change.sql, 3, QDateTime::currentMSecsSinceEpoch() - retention) != SQLITE_OK
        || (restore && !change.bind(4, newId())) || sqlite3_step(change.sql) != SQLITE_DONE)
        return fail(unavailable());
    if (sqlite3_changes(db_) != 1) {
        refreshDeleted();
        return fail(tr("This deleted note has changed or expired. Review Recently Deleted and try again."));
    }
    clearError();
    if (restore && collection_.isEmpty())
        refresh();
    refreshDeleted();
    return true;
}
} // namespace HyprShelld
