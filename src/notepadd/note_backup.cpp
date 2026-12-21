#include "note_backup.h"

#include "accountsd/fastmail_note_mime.h"
#include "editor_tabs.h"
#include "note_backup_file.h"
#include "note_image.h"
#include "note_storage.h"

#include <QFutureWatcher>
#include <QtConcurrentRun>

namespace HyprShelld {
using namespace NoteStorage;
using namespace NoteBackupArchive;

namespace {
using NoteOrganization::key;

struct Existing {
    QSet<QString> active, titles, deleted, other;

    bool load(sqlite3 *db)
    {
        Statement rows(db, "SELECT id,collection='',deleted_at,CASE WHEN collection='' AND deleted_at=0 THEN title END FROM notes");
        if (!rows.sql)
            return false;
        int status;
        while ((status = sqlite3_step(rows.sql)) == SQLITE_ROW) {
            if (!sqlite3_column_int(rows.sql, 1))
                other.insert(rows.text(0));
            else if (sqlite3_column_int64(rows.sql, 2))
                deleted.insert(rows.text(0));
            else {
                active.insert(rows.text(0));
                titles.insert(key(rows.text(3)));
            }
        }
        return status == SQLITE_DONE;
    }

    QString conflict(const Record &note) const
    {
        if (active.contains(note.id))
            return "existing";
        if (deleted.contains(note.id))
            return "deleted";
        if (titles.contains(key(note.title)))
            return "title";
        return {};
    }
};

bool addFolder(sqlite3 *db, const QString &name)
{
    Statement folder(db, "INSERT INTO note_folders(collection,key,name) VALUES('',?,?)"
                         " ON CONFLICT(collection,key) DO NOTHING");
    return folder.run({key(name), name});
}

bool insertNote(sqlite3 *db, const Record &note, const QString &id)
{
    Statement insert(db, "INSERT INTO notes(id,title,preview,revision,pinned,updated,body) VALUES(?,?,?,?,?,?,?)");
    if (!insert.bind(1, id) || !insert.bind(2, note.title) || !insert.bind(3, previewOf(note.text))
        || !insert.bind(4, newId()) || sqlite3_bind_int(insert.sql, 5, note.pinned) != SQLITE_OK
        || sqlite3_bind_int64(insert.sql, 6, note.updated) != SQLITE_OK || !insert.bind(7, note.text)
        || sqlite3_step(insert.sql) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return false;
    if (!note.folder.isEmpty() && !addFolder(db, note.folder))
        return false;
    if (!note.folder.isEmpty() || !note.tags.isEmpty()) {
        Statement labels(db, "INSERT INTO note_labels(note,folder_key,folder,tags,version) VALUES(?,?,?,?,?)");
        if (!labels.run({id, key(note.folder), note.folder, note.tags.join(u','), newId()}) || sqlite3_changes(db) != 1)
            return false;
    }
    if (note.originalImages >= 0) {
        const auto source = Accounts::FastmailNoteMime::decode(note.original);
        const auto text = source["content"].toString();
        Statement original(db, "INSERT INTO note_originals(id,images,mime,title,preview,body) VALUES(?,?,?,?,?,?)");
        if (source.isEmpty() || !original.bind(1, id)
            || sqlite3_bind_int(original.sql, 2, note.originalImages) != SQLITE_OK
            || sqlite3_bind_blob(original.sql, 3, note.original.constData(), note.original.size(), SQLITE_TRANSIENT) != SQLITE_OK
            || !original.bind(4, source["title"].toString()) || !original.bind(5, previewOf(text)) || !original.bind(6, text)
            || sqlite3_step(original.sql) != SQLITE_DONE || sqlite3_changes(db) != 1)
            return false;
    }
    return true;
}
} // namespace

NoteBackup::NoteBackup(EditorTabs &tabs) : tabs_(tabs) {}

void NoteBackup::clear()
{
    if (busy_)
        return;
    preview_.reset();
    message_.clear();
    filename_.clear();
    error_.clear();
    emit changed();
}

bool NoteBackup::fail(const QString &error)
{
    error_ = error;
    emit changed();
    return false;
}

bool NoteBackup::start(std::function<Result()> operation)
{
    if (busy_)
        return false;
    auto *library = tabs_.library();
    if (!library->available() || !library->collection().isEmpty())
        return fail(tr("Open On This Computer to back up or restore notes."));
    // Do not commit unrelated account edits as a side effect of a local backup.
    for (int i = 0; i < tabs_.rowCount(); ++i) {
        const auto *doc = tabs_.documents_.at(i);
        if (!doc->noteId().isEmpty() && doc->collection().isEmpty() && !tabs_.flushNotes(i, false))
            return fail(tr("Save your local note edits before continuing."));
    }
    busy_ = true;
    error_.clear();
    filename_.clear();
    message_.clear();
    emit changed();
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher] {
        auto result = watcher->result();
        watcher->deleteLater();
        if (result.restored && !tabs_.library()->refresh())
            result.error = tr("Notes were restored. Reopen the library to refresh the list.");
        preview_ = std::move(result.preview);
        error_ = result.error;
        filename_ = result.filename;
        message_ = result.message;
        busy_ = false;
        emit changed();
    });
    watcher->setFuture(QtConcurrent::run(std::move(operation)));
    return true;
}

bool NoteBackup::save(const QUrl &folder)
{
    return start([folder] { return exportNotes(folder); });
}

bool NoteBackup::inspect(const QUrl &file)
{
    return start([file] { return inspectFile(file); });
}

bool NoteBackup::restore(const QStringList &ids, bool includeEmptyFolders)
{
    if (busy_ || !preview_)
        return false;
    const QSet<QString> selected(ids.cbegin(), ids.cend());
    QSet<QString> known;
    for (const auto &note : std::as_const(preview_->data.notes))
        known.insert(note.id);
    if (selected.size() != ids.size() || !known.contains(selected)
        || (selected.isEmpty() && (!includeEmptyFolders || preview_->emptyFolders.isEmpty())))
        return fail(tr("Select notes or empty folders from this backup."));
    // Restore only the validated snapshot. Do not reopen a path that may
    // have been replaced between preview and confirmation.
    return start([preview = *preview_, selected, includeEmptyFolders] {
        return recover(preview, selected, includeEmptyFolders);
    });
}

QString NoteBackup::validate(const Backup &backup)
{
    const auto invalid = tr("The backup contains invalid notes, folders or tags.");
    QSet<QString> folders;
    for (const auto &name : backup.folders) {
        if (name.isEmpty() || NoteOrganization::clean(name, false) != name || folders.contains(key(name)))
            return invalid;
        folders.insert(key(name));
    }
    for (const auto &note : backup.notes) {
        const QUuid uuid(note.id);
        if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != note.id || !validTitle(note.title)
            || !validText(note.text) || note.updated < 0 || note.updated > 253402300799999LL
            || (!note.folder.isEmpty() && (!folders.contains(key(note.folder))
                || NoteOrganization::clean(note.folder, false) != note.folder)))
            return invalid;
        QSet<QString> tags;
        for (const auto &name : note.tags) {
            if (name.isEmpty() || NoteOrganization::clean(name, true) != name || tags.contains(key(name)))
                return invalid;
            tags.insert(key(name));
        }
        for (const auto &image : note.images) {
            if (!NoteLibrary::validCaption(image.caption) || image.caption.trimmed() != image.caption
                || (image.mimeType != "image/png" && image.mimeType != "image/jpeg" && image.mimeType != "image/webp")
                || NoteImage::decode(image.bytes, image.mimeType).isNull())
                return tr("A picture or caption is damaged or unsupported.");
        }
        if (note.originalImages >= 0
            && Accounts::FastmailNoteMime::decode(note.original)["images"].toInt(-1) != note.originalImages)
            return tr("A retained original message could not be verified.");
    }
    return {};
}

NoteBackup::Result NoteBackup::exportNotes(const QUrl &folder)
{
    Result result;
    result.error = unavailable();
    Backup data;
    {
        // This worker owns a separate connection. Hold the read transaction
        // only while copying the snapshot, never while writing the archive.
        NoteLibrary library;
        if (!library.connectStorage() || !Statement(library.db_, "BEGIN").run())
            return result;
        const auto catalog = NoteOrganization::load(library.db_, {});
        if (!catalog)
            return result;
        data.folders = catalog->folders;
        Statement rows(library.db_, "SELECT id,title,body,pinned,updated,revision,"
            "(SELECT images FROM note_originals WHERE id=notes.id) FROM notes"
            " WHERE collection='' AND deleted_at=0 ORDER BY pinned DESC,updated DESC,rowid DESC");
        if (!rows.sql)
            return result;
        qsizetype bytes = 0;
        int pictures = 0;
        int status;
        while ((status = sqlite3_step(rows.sql)) == SQLITE_ROW) {
            Record note;
            note.id = rows.text(0);
            note.title = rows.text(1);
            note.text = rows.text(2);
            if (note.text.isNull() && sqlite3_column_bytes(rows.sql, 2))
                return result;
            note.pinned = sqlite3_column_int(rows.sql, 3);
            note.updated = sqlite3_column_int64(rows.sql, 4);
            const auto labels = catalog->byNote.value(note.id);
            note.folder = labels.folder;
            note.tags = labels.tags;
            const auto revision = rows.text(5);
            auto images = library.localImages(note.id, revision);
            if (!images)
                return result;
            note.images = std::move(*images);
            if (sqlite3_column_type(rows.sql, 6) != SQLITE_NULL) {
                note.originalImages = sqlite3_column_int(rows.sql, 6);
                note.original = library.originalMessage(note.id, revision);
                if (note.original.isEmpty())
                    return result;
            }
            bytes += sqlite3_column_bytes(rows.sql, 2) + note.original.size();
            for (const auto &image : std::as_const(note.images))
                bytes += image.bytes.size();
            const auto count = note.images.size() + qMax(0, note.originalImages);
            if (data.notes.size() >= maxNotes || bytes > maxArchiveBytes || count > maxPictures - pictures) {
                result.error = tr("This library exceeds the backup limits. No backup was written.");
                return result;
            }
            pictures += count;
            data.notes.append(std::move(note));
        }
        if (status != SQLITE_DONE)
            return result;
    }
    if (data.notes.isEmpty() && data.folders.isEmpty()) {
        result.error = tr("There are no local notes or folders to back up.");
        return result;
    }
    result.error = validate(data);
    if (!result.error.isEmpty())
        return result;
    const auto bytes = encode(data, result.error);
    if (bytes.isEmpty())
        return result;
    result.filename = NoteBackupFile::save(folder, bytes, result.error);
    if (!result.filename.isEmpty()) {
        result.message = data.notes.isEmpty() ? tr("Saved empty folders in %1").arg(result.filename)
            : data.notes.size() == 1 ? tr("Saved 1 note in %1").arg(result.filename)
            : tr("Saved %1 notes in %2").arg(data.notes.size()).arg(result.filename);
    }
    return result;
}

NoteBackup::Result NoteBackup::inspectFile(const QUrl &file)
{
    Result result;
    const auto bytes = NoteBackupFile::read(file, result.error);
    if (bytes.isEmpty())
        return result;
    auto data = decode(bytes, result.error);
    if (!data)
        return result;
    result.error = validate(*data);
    if (!result.error.isEmpty())
        return result;
    NoteLibrary library;
    Existing existing;
    if (!library.connectStorage() || !existing.load(library.db_)) {
        result.error = unavailable();
        return result;
    }
    auto &preview = result.preview.emplace();
    preview.data = std::move(*data);
    QSet<QString> used;
    for (const auto &note : std::as_const(preview.data.notes)) {
        used.insert(key(note.folder));
        preview.entries.append(QVariantMap{
            {"id", note.id}, {"title", note.title}, {"preview", previewOf(note.text)}, {"pinned", note.pinned},
            {"folder", note.folder}, {"tags", note.tags}, {"updated", note.updated},
            {"pictureCount", note.images.size() + qMax(0, note.originalImages)}, {"conflict", existing.conflict(note)}
        });
    }
    for (const auto &folder : std::as_const(preview.data.folders))
        if (!used.contains(key(folder)))
            preview.emptyFolders.append(folder);
    return result;
}

NoteBackup::Result NoteBackup::recover(const Preview &preview, const QSet<QString> &ids, bool includeEmptyFolders)
{
    Result result;
    result.error = tr("Could not restore the selection. No notes were added. Check storage and try again.");
    NoteLibrary library;
    if (!library.connectStorage())
        return result;
    Transaction transaction(library.db_);
    Existing existing;
    if (!transaction || !existing.load(library.db_))
        return result;
    if (includeEmptyFolders)
        for (const auto &name : preview.emptyFolders)
            if (!addFolder(library.db_, name))
                return result;
    // Reverse insertion preserves the original relative order for equal timestamps.
    for (qsizetype i = preview.data.notes.size(); i-- > 0;) {
        const auto &note = preview.data.notes.at(i);
        if (!ids.contains(note.id))
            continue;
        const auto conflict = existing.conflict(note);
        if (conflict != preview.entries.at(i).toMap().value("conflict").toString()) {
            result.error = tr("The library changed. Review the backup again. No notes were added.");
            return result;
        }
        NoteLibrary::Note restored;
        restored.id = !conflict.isEmpty() || existing.other.contains(note.id) ? newId() : note.id;
        if (!insertNote(library.db_, note, restored.id))
            return result;
        if (!note.images.isEmpty()) {
            auto images = note.images;
            for (auto &image : images)
                image.id = newId();
            if (!library.insertImages(restored, images).isEmpty())
                return result;
        }
    }
    if (!transaction.commit())
        return result;
    result.restored = true;
    result.error.clear();
    result.message = ids.isEmpty() ? tr("Restored empty folders.") :
        ids.size() == 1 ? tr("Restored 1 note.") : tr("Restored %1 notes.").arg(ids.size());
    return result;
}
} // namespace HyprShelld
