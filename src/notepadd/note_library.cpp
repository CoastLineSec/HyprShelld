#include "note_library.h"

#include "state_directory.h"
#include "note_storage.h"
#include "text_document.h"

#include <QDateTime>
#include <QFile>
#include <QMap>
#include <QUrl>

#include <sqlite3.h>
#include <unistd.h>

namespace HyprShelld {
using namespace NoteStorage;
namespace {
constexpr auto filename = "notes.sqlite3";
enum Role { Id = Qt::UserRole + 1, Title, Preview, Pinned, Revision, Updated, State, ReadOnly, HasOriginal, LocalImageCount };

bool validImageId(const QString &id)
{
    const QUuid value(id);
    return !value.isNull() && value.toString(QUuid::WithoutBraces) == id;
}

bool supportedImage(const QByteArray &type)
{
    return type == "image/png" || type == "image/jpeg" || type == "image/webp";
}

bool validCaption(const QString &caption)
{
    if (caption.trimmed().size() > NoteLibrary::maxCaptionLength || !caption.isValidUtf16())
        return false;
    for (const auto ch : caption) {
        if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
            return false;
    }
    return true;
}

bool migrate(sqlite3 *db)
{
    Statement version(db, "PRAGMA user_version");
    if (!version.sql || sqlite3_step(version.sql) != SQLITE_ROW)
        return false;
    const int schema = sqlite3_column_int(version.sql, 0);
    if (schema < 0 || schema >= 4)
        return schema == 4;
    sqlite3_reset(version.sql);
    // Empty collection always means local. Existing notes never enter an
    // account queue, including on an interrupted upgrade.
    Transaction transaction(db);
    if (!transaction)
        return false;
    if (schema == 0 && sqlite3_exec(db, R"SQL(
        CREATE TABLE collections(id TEXT PRIMARY KEY,account TEXT NOT NULL,label TEXT NOT NULL,
            disconnected INTEGER NOT NULL DEFAULT 0) STRICT;
        ALTER TABLE notes ADD COLUMN collection TEXT NOT NULL DEFAULT '';
        ALTER TABLE notes ADD COLUMN remote TEXT NOT NULL DEFAULT '';
        ALTER TABLE notes ADD COLUMN etag TEXT NOT NULL DEFAULT '';
        ALTER TABLE notes ADD COLUMN state TEXT NOT NULL DEFAULT ''
            CHECK(state IN ('','queued','uncertain','deleting'));
        ALTER TABLE notes ADD COLUMN readonly INTEGER NOT NULL DEFAULT 0;
        CREATE UNIQUE INDEX notes_remote ON notes(collection,remote) WHERE remote!='';
        CREATE INDEX notes_collection ON notes(collection,pinned,updated);
    )SQL", nullptr, nullptr, nullptr) != SQLITE_OK)
        return false;
    if (schema < 2 && sqlite3_exec(db, R"SQL(
        ALTER TABLE collections ADD COLUMN provider TEXT NOT NULL DEFAULT 'nextcloud'
            CHECK(provider IN ('nextcloud','fastmail'));
        CREATE TABLE note_originals(
            id TEXT PRIMARY KEY REFERENCES notes(id) ON DELETE CASCADE,
            images INTEGER NOT NULL CHECK(images>=0), mime BLOB NOT NULL,
            title TEXT NOT NULL, preview TEXT NOT NULL, body TEXT NOT NULL
        ) STRICT;
    )SQL", nullptr, nullptr, nullptr) != SQLITE_OK)
        return false;
    // Local pictures have their own insertion order. Retained Fastmail
    // messages and their embedded parts stay in note_originals.
    if (schema < 3 && sqlite3_exec(db, R"SQL(
        CREATE TABLE note_images(
            position INTEGER PRIMARY KEY,
            note TEXT NOT NULL REFERENCES notes(id) ON DELETE CASCADE,
            id TEXT NOT NULL UNIQUE,
            mime_type TEXT NOT NULL CHECK(mime_type IN ('image/png','image/jpeg','image/webp')),
            bytes BLOB NOT NULL CHECK(length(bytes) BETWEEN 1 AND 8388608)
        ) STRICT;
        CREATE INDEX note_images_order ON note_images(note,position);
    )SQL", nullptr, nullptr, nullptr) != SQLITE_OK)
        return false;
    // Keep order and captions separate so a move never rewrites image BLOBs.
    return sqlite3_exec(db, R"SQL(
        CREATE TABLE note_image_details(
            image TEXT PRIMARY KEY REFERENCES note_images(id) ON DELETE CASCADE,
            ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 15),
            caption TEXT NOT NULL DEFAULT '' CHECK(length(caption)<=240)
        ) STRICT;
        INSERT INTO note_image_details(image,ordinal)
            SELECT id,row_number() OVER (PARTITION BY note ORDER BY position)-1 FROM note_images;
        PRAGMA user_version=4;
    )SQL", nullptr, nullptr, nullptr) == SQLITE_OK && transaction.commit();
}

} // namespace

NoteLibrary::NoteLibrary(QObject *parent) : QAbstractListModel(parent) {}

NoteLibrary::~NoteLibrary()
{
    sqlite3_close(db_);
}

QString NoteLibrary::directoryPath()
{
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return base.startsWith('/') ? QDir::cleanPath(base + "/hyprshelld/notepadd") : QString{};
}

int NoteLibrary::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QHash<int, QByteArray> NoteLibrary::roleNames() const
{
    return {{Id, "noteId"}, {Title, "title"}, {Preview, "preview"}, {Pinned, "pinned"},
            {Revision, "revision"}, {Updated, "updated"}, {State, "syncState"}, {ReadOnly, "lockedNote"},
            {HasOriginal, "hasOriginal"}, {LocalImageCount, "localImageCount"}};
}

QVariant NoteLibrary::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.row() >= count() || index.column() != 0)
        return {};
    const auto &row = rows_.at(index.row());
    switch (role) {
    case Id: return row.id;
    case Title: return row.title;
    case Preview: return row.preview;
    case Pinned: return row.pinned;
    case Revision: return row.revision;
    case Updated: return row.updated;
    case State: return row.state;
    case ReadOnly: return row.readOnly;
    case HasOriginal: return row.hasOriginal;
    case LocalImageCount: return row.localImageCount;
    default: return {};
    }
}

bool NoteLibrary::fail(const QString &message)
{
    if (message != error_) {
        error_ = message;
        emit errorChanged();
    }
    return false;
}

void NoteLibrary::clearError()
{
    if (!error_.isEmpty()) {
        error_.clear();
        emit errorChanged();
    }
}

bool NoteLibrary::open()
{
    if (db_)
        return refresh();
    const auto path = directoryPath();
    const int directory = openPrivateDatabase(path, filename);
    if (directory < 0)
        return fail(unavailable());

    const auto flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOFOLLOW;
    const auto result = sqlite3_open_v2(QFile::encodeName(path + '/' + filename), &db_, flags, nullptr);
    ::close(directory);
    if (result == SQLITE_OK) {
        sqlite3_limit(db_, SQLITE_LIMIT_LENGTH, maxOriginalBytes + maxBytes + 8192);
        if (sqlite3_exec(db_, R"SQL(
            PRAGMA trusted_schema=OFF;
            PRAGMA foreign_keys=ON;
            PRAGMA journal_mode=DELETE;
            PRAGMA synchronous=FULL;
            PRAGMA secure_delete=ON;
            CREATE TABLE IF NOT EXISTS notes(
                id TEXT PRIMARY KEY, title TEXT NOT NULL, preview TEXT NOT NULL,
                revision TEXT NOT NULL, pinned INTEGER NOT NULL CHECK(pinned IN (0,1)),
                updated INTEGER NOT NULL, body TEXT NOT NULL
            ) STRICT;
            CREATE INDEX IF NOT EXISTS notes_order ON notes(pinned, updated);
        )SQL", nullptr, nullptr, nullptr) == SQLITE_OK && migrate(db_) && refresh()) {
            emit availableChanged();
            return true;
        }
    }
    sqlite3_close(db_);
    db_ = nullptr;
    return fail(unavailable());
}

bool NoteLibrary::select(const QString &collection)
{
    const auto previous = collection_;
    collection_ = collection;
    if (!refresh()) {
        collection_ = previous;
        return false;
    }
    if (previous != collection)
        emit collectionChanged();
    return true;
}

void NoteLibrary::setQuery(const QString &query)
{
    if (query_ == query)
        return;
    query_ = query;
    if (db_)
        refresh();
    emit queryChanged();
}

bool NoteLibrary::refresh()
{
    // Keep only small summaries in the model. A literal Unicode search inspects
    // one body at a time, without SQL LIKE wildcards or ASCII-only case folding.
    const auto filter = query_.trimmed();
    Statement rows(db_, "SELECT id,title,preview,revision,pinned,updated,CASE WHEN ? THEN body END,state,readonly"
                        ",EXISTS(SELECT 1 FROM note_originals WHERE id=notes.id)"
                        ",(SELECT count(*) FROM note_images WHERE note=notes.id)"
                        " FROM notes WHERE collection=? AND state!='deleting' ORDER BY pinned DESC, updated DESC, rowid DESC");
    if (!rows.bind(2, collection_) || sqlite3_bind_int(rows.sql, 1, !filter.isEmpty()) != SQLITE_OK)
        return fail(unavailable());

    QList<Row> results;
    int status;
    while ((status = sqlite3_step(rows.sql)) == SQLITE_ROW) {
        Row row{rows.text(0), rows.text(1), rows.text(2), rows.text(3),
                sqlite3_column_int(rows.sql, 4) != 0, sqlite3_column_int64(rows.sql, 5),
                rows.text(7), sqlite3_column_int(rows.sql, 8) != 0, sqlite3_column_int(rows.sql, 9) != 0,
                sqlite3_column_int(rows.sql, 10)};
        if (QUuid::fromString(row.id).isNull() || QUuid::fromString(row.revision).isNull()
            || !validTitle(row.title) || row.preview.size() > 160)
            return fail(unavailable());
        if (filter.isEmpty() || row.title.contains(filter, Qt::CaseInsensitive)
            || rows.text(6).contains(filter, Qt::CaseInsensitive))
            results.append(std::move(row));
    }
    if (status != SQLITE_DONE)
        return fail(unavailable());

    const int previous = count();
    beginResetModel();
    rows_ = std::move(results);
    endResetModel();
    if (previous != count())
        emit countChanged();
    clearError();
    return true;
}

std::optional<NoteLibrary::Note> NoteLibrary::read(const QString &id)
{
    Statement row(db_, "SELECT title,body,revision,pinned,updated,collection,remote,etag,state,readonly,"
                       "COALESCE((SELECT images FROM note_originals WHERE id=notes.id),-1),"
                       "(SELECT count(*) FROM note_images WHERE note=notes.id) FROM notes WHERE id=?");
    if (!row.bind(1, id.toUtf8())) {
        fail(unavailable());
        return {};
    }
    const int status = sqlite3_step(row.sql);
    if (status != SQLITE_ROW) {
        if (status == SQLITE_DONE)
            replaceRow(id, nullptr);
        fail(status == SQLITE_DONE ? tr("This note no longer exists.") : unavailable());
        return {};
    }
    Note note{id, row.text(0), row.text(1), row.text(2), sqlite3_column_int(row.sql, 3) != 0,
              row.text(5), row.text(6), row.text(7), row.text(8), sqlite3_column_int(row.sql, 9) != 0,
              sqlite3_column_int(row.sql, 10), sqlite3_column_int(row.sql, 11)};
    if (!validTitle(note.title) || !validText(note.text) || sqlite3_column_bytes(row.sql, 1) > maxBytes
        || QUuid::fromString(note.revision).isNull() || (note.text.isNull() && sqlite3_column_bytes(row.sql, 1))) {
        fail(tr("This note is damaged or contains unsupported text."));
        return {};
    }
    // Another session may have changed a closed note since the list was loaded.
    Row fresh{id, note.title, previewOf(note.text), note.revision, note.pinned, sqlite3_column_int64(row.sql, 4),
              note.state, note.readOnly, note.imageCount >= 0, note.localImageCount};
    if (note.collection == collection_ && note.state != "deleting")
        replaceRow(id, &fresh, note.text);
    clearError();
    return note;
}

std::optional<NoteLibrary::Note> NoteLibrary::create(const QString &title, const QString &text, const QString &collection)
{
    return write({newId(), title, text, {}, false, collection, {}, {}, {}}, true);
}

std::optional<NoteLibrary::Note> NoteLibrary::update(const Note &note)
{
    return write(note, false);
}

std::optional<NoteLibrary::Note> NoteLibrary::write(Note note, bool creating, bool fromServer,
                                                    const QByteArray &original)
{
    note.title = note.title.trimmed();
    if (!validTitle(note.title)) {
        fail(tr("Choose a single-line title between 1 and 120 characters."));
        return {};
    }
    const auto body = note.text.size() <= maxBytes ? note.text.toUtf8() : QByteArray{};
    if (body.size() > maxBytes || !validText(note.text)) {
        fail(tr("Notes support plain text up to 2 MiB."));
        return {};
    }
    bool scheduleUpload = false;
    if (!fromServer && !note.collection.isEmpty()) {
        Statement provider(db_, "SELECT provider FROM collections WHERE id=?");
        if (!provider.bind(1, note.collection) || sqlite3_step(provider.sql) != SQLITE_ROW) {
            fail(unavailable());
            return {};
        }
        scheduleUpload = provider.text(0) == "nextcloud";
        if (note.readOnly || note.state == "deleting" || (scheduleUpload && note.text.contains(QChar(0xfeff)))) {
            fail(tr("This text cannot be saved to this account. Save a local copy instead."));
            return {};
        }
        if (note.state != "uncertain")
            note.state = "queued";
    }
    Row row{note.id, note.title, previewOf(note.text), newId(), note.pinned, QDateTime::currentMSecsSinceEpoch(),
            note.state, note.readOnly, note.imageCount >= 0, note.localImageCount};
    // Never expose a new text projection without committing the exact source
    // that produced it. Local edits leave this separate record untouched.
    std::optional<Transaction> transaction;
    if (!original.isEmpty()) {
        transaction.emplace(db_);
        if (!*transaction || !fromServer || original.size() > maxOriginalBytes || note.imageCount < 0) {
            fail(unavailable());
            return {};
        }
    }
    Statement save(db_, creating
        ? "INSERT INTO notes(title,preview,revision,pinned,updated,body,id,collection,remote,etag,state,readonly)"
          " SELECT ?,?,?,?,?,?,?,?,?,?,?,? WHERE ?8='' OR EXISTS(SELECT 1 FROM collections WHERE id=?8 AND disconnected=0)"
        : "UPDATE notes SET title=?,preview=?,revision=?,pinned=?,updated=?,body=?,collection=?8,remote=?9,"
          "etag=?10,state=?11,readonly=?12 WHERE id=?7 AND revision=?13 AND (?14 OR (collection=?8 AND readonly=0 AND state!='deleting'))");
    if (!save.bind(1, row.title.toUtf8()) || !save.bind(2, row.preview.toUtf8()) || !save.bind(3, row.revision.toUtf8())
        || sqlite3_bind_int(save.sql, 4, row.pinned) != SQLITE_OK
        || sqlite3_bind_int64(save.sql, 5, row.updated) != SQLITE_OK || !save.bind(6, body)
        || !save.bind(7, note.id) || !save.bind(8, note.collection) || !save.bind(9, note.remote)
        || !save.bind(10, note.etag) || !save.bind(11, note.state) || sqlite3_bind_int(save.sql, 12, note.readOnly) != SQLITE_OK
        || (!creating && (!save.bind(13, note.revision) || sqlite3_bind_int(save.sql, 14, fromServer) != SQLITE_OK))
        || sqlite3_step(save.sql) != SQLITE_DONE) {
        fail(unavailable());
        return {};
    }
    if (sqlite3_changes(db_) != 1) {
        refresh();
        fail(conflict());
        return {};
    }
    if (transaction) {
        Statement source(db_, "INSERT INTO note_originals(id,images,mime,title,preview,body)"
                              " SELECT id,?,?,title,preview,body FROM notes WHERE id=?"
                              " ON CONFLICT(id) DO UPDATE SET images=excluded.images,mime=excluded.mime,"
                              " title=excluded.title,preview=excluded.preview,body=excluded.body");
        if (!source.bind(3, note.id) || sqlite3_bind_int(source.sql, 1, note.imageCount) != SQLITE_OK
            || sqlite3_bind_blob(source.sql, 2, original.constData(), original.size(), SQLITE_TRANSIENT) != SQLITE_OK
            || sqlite3_step(source.sql) != SQLITE_DONE || sqlite3_changes(db_) != 1 || !transaction->commit()) {
            fail(unavailable());
            return {};
        }
    }
    note.revision = row.revision;
    replaceRow(note.id, note.collection == collection_ && note.state != "deleting" ? &row : nullptr, note.text);
    if (scheduleUpload)
        emit pendingChange();
    clearError();
    return note;
}

bool NoteLibrary::beginPublication(Note &draft)
{
    // Fork the draft and restore its source before any bytes leave the PC.
    // A crash cannot strand the original behind the new copy's identity.
    Transaction transaction(db_);
    const auto uuid = newId(), revision = newId();
    Statement pending(db_, "UPDATE notes SET remote=?,etag='',revision=?,state='uncertain'"
                           " WHERE id=? AND revision=? AND collection=? AND state='queued'"
                           " AND EXISTS(SELECT 1 FROM collections WHERE id=notes.collection"
                           " AND provider='fastmail' AND disconnected=0)");
    if (!transaction || !pending.run({uuid, revision, draft.id, draft.revision, draft.collection})
        || sqlite3_changes(db_) != 1)
        return fail(conflict());
    if (!draft.remote.isEmpty()) {
        const auto restored = newId();
        Statement restore(db_, "INSERT INTO notes(id,title,preview,revision,pinned,updated,body,collection,remote,etag)"
                               " SELECT ?,title,preview,?,0,?,body,?,?,? FROM note_originals WHERE id=?");
        if (!restore.run({restored, newId(), QString::number(QDateTime::currentMSecsSinceEpoch()),
                          draft.collection, draft.remote, draft.etag, draft.id}) || sqlite3_changes(db_) != 1
            || !Statement(db_, "UPDATE note_originals SET id=? WHERE id=?").run({restored, draft.id})
            || sqlite3_changes(db_) != 1)
            return fail(unavailable());
    }
    if (!transaction.commit())
        return fail(unavailable());
    draft.remote = uuid;
    draft.etag.clear();
    draft.revision = revision;
    draft.state = "uncertain";
    draft.imageCount = -1;
    refresh();
    return true;
}

bool NoteLibrary::remove(const QString &id, const QString &revision)
{
    const auto note = read(id);
    if (!note || note->revision != revision)
        return fail(conflict());
    if (note->readOnly || note->state == "uncertain" || note->state == "deleting"
        || (!note->remote.isEmpty() && note->imageCount >= 0))
        return fail(tr("This note cannot be deleted. Review its sync status."));
    const bool remote = !note->remote.isEmpty();
    Statement erase(db_, remote
        ? "UPDATE notes SET state='deleting',revision=?3 WHERE id=?1 AND revision=?2"
        : "DELETE FROM notes WHERE id=? AND revision=?");
    if (remote && !erase.bind(3, newId()))
        return fail(unavailable());
    if (!erase.bind(1, id.toUtf8()) || !erase.bind(2, revision.toUtf8()) || sqlite3_step(erase.sql) != SQLITE_DONE)
        return fail(unavailable());
    if (sqlite3_changes(db_) != 1) {
        refresh();
        return fail(conflict());
    }
    replaceRow(id, nullptr);
    clearError();
    if (remote)
        emit pendingChange();
    return true;
}

std::optional<QList<NoteLibrary::Image>> NoteLibrary::localImages(const QString &id, const QString &revision)
{
    // Keep the revision check and all image reads in one SQLite snapshot.
    // A valid note with no pictures returns a single row of NULLs.
    Statement rows(db_, "SELECT i.id,i.mime_type,i.bytes,d.ordinal,d.caption FROM notes AS n"
                        " LEFT JOIN note_images AS i ON i.note=n.id"
                        " LEFT JOIN note_image_details AS d ON d.image=i.id"
                        " WHERE n.id=? AND n.revision=? AND n.collection='' AND n.readonly=0"
                        " AND n.state='' AND n.remote=''");
    if (!rows.bind(1, id) || !rows.bind(2, revision)) {
        fail(unavailable());
        return {};
    }
    // Order at most sixteen entries in memory, without sorting BLOBs through SQLite.
    QMap<int, Image> result;
    int total = 0;
    int status = sqlite3_step(rows.sql);
    if (status == SQLITE_DONE) {
        fail(tr("This local note changed or is unavailable. Reopen it and try again."));
        return {};
    }
    for (; status == SQLITE_ROW; status = sqlite3_step(rows.sql)) {
        if (sqlite3_column_type(rows.sql, 0) == SQLITE_NULL)
            continue;
        const auto imageId = rows.text(0);
        const auto type = rows.text(1).toUtf8();
        const int ordinal = sqlite3_column_int(rows.sql, 3);
        const auto caption = rows.text(4);
        const auto *data = static_cast<const char *>(sqlite3_column_blob(rows.sql, 2));
        const int size = sqlite3_column_bytes(rows.sql, 2);
        if (!validImageId(imageId) || !supportedImage(type) || sqlite3_column_type(rows.sql, 3) != SQLITE_INTEGER
            || ordinal < 0 || ordinal >= maxImages || result.contains(ordinal) || !validCaption(caption)
            || (caption.isNull() && sqlite3_column_bytes(rows.sql, 4))
            || !data || size <= 0 || size > maxImageBytes || size > maxTotalImageBytes - total) {
            fail(tr("This note contains damaged or unsupported images."));
            return {};
        }
        result.insert(ordinal, Image{imageId, QByteArray(data, size), type, caption});
        total += size;
    }
    if (status != SQLITE_DONE || (!result.isEmpty() && result.lastKey() != result.size() - 1)) {
        fail(unavailable());
        return {};
    }
    clearError();
    return result.values();
}

struct NoteLibrary::ImageChange {
    enum Kind { Add, Remove, Move, Caption } kind;
    QString imageId{};
    int toIndex = 0;
    QString caption{};
    QList<Image> images{};
};

std::optional<NoteLibrary::Note> NoteLibrary::addImages(const QString &id, const QString &revision,
                                                      const QList<Image> &images)
{
    if (images.isEmpty() || images.size() > maxImages) {
        fail(tr("Select between 1 and 16 images."));
        return {};
    }
    for (const auto &image : images) {
        if (!validImageId(image.id) || !supportedImage(image.mimeType) || image.bytes.isEmpty()
            || image.bytes.size() > maxImageBytes) {
            fail(tr("Choose PNG, JPEG or WebP images up to 8 MiB each."));
            return {};
        }
        if (!validCaption(image.caption)) {
            fail(tr("Use a single line of up to 240 characters for each caption."));
            return {};
        }
    }
    return changeImages(id, revision, {.kind = ImageChange::Add, .images = images});
}

std::optional<NoteLibrary::Note> NoteLibrary::removeImage(const QString &id, const QString &revision,
                                                        const QString &imageId)
{
    return changeImages(id, revision, {.kind = ImageChange::Remove, .imageId = imageId});
}

std::optional<NoteLibrary::Note> NoteLibrary::moveImage(const QString &id, const QString &revision,
                                                      const QString &imageId, int toIndex)
{
    return changeImages(id, revision, {.kind = ImageChange::Move, .imageId = imageId, .toIndex = toIndex});
}

std::optional<NoteLibrary::Note> NoteLibrary::setImageCaption(const QString &id, const QString &revision,
                                                            const QString &imageId, const QString &caption)
{
    if (!validCaption(caption)) {
        fail(tr("Use a single line of up to 240 characters for the caption."));
        return {};
    }
    return changeImages(id, revision, {.kind = ImageChange::Caption, .imageId = imageId,
                                        .caption = caption.trimmed()});
}

std::optional<NoteLibrary::Note> NoteLibrary::changeImages(const QString &id, const QString &revision,
                                                         const ImageChange &change)
{
    if (change.kind != ImageChange::Add && !validImageId(change.imageId)) {
        fail(tr("Choose an image in this note."));
        return {};
    }
    auto note = read(id);
    if (!note)
        return {};
    if (!note->collection.isEmpty() || note->readOnly || !note->state.isEmpty() || !note->remote.isEmpty()) {
        fail(tr("Images can only be changed in writable notes on this computer."));
        return {};
    }
    if (note->revision != revision) {
        fail(conflict());
        return {};
    }
    // Error handlers can read the library synchronously. Finish the transaction
    // before notifying them, so they cannot see a partially inserted batch.
    qint64 updated = 0;
    if (const auto error = writeImages(*note, change, updated); !error.isEmpty()) {
        fail(error);
        return {};
    }
    if (note->revision == revision) {
        // An unchanged caption or position rolled back the tentative timestamp.
        clearError();
        return note;
    }
    Row row{id, note->title, previewOf(note->text), note->revision, note->pinned, updated,
            note->state, note->readOnly, note->imageCount >= 0, note->localImageCount};
    if (collection_.isEmpty())
        replaceRow(id, &row, note->text);
    clearError();
    return note;
}

QString NoteLibrary::writeImages(Note &note, const ImageChange &change, qint64 &updated)
{
    Transaction transaction(db_);
    Statement touch(db_, "UPDATE notes SET revision=?,updated=max(updated+1,?)"
                        " WHERE id=? AND revision=? AND collection='' AND readonly=0"
                        " AND state='' AND remote='' RETURNING updated");
    const auto next = newId();
    if (!transaction || !touch.bind(1, next)
        || sqlite3_bind_int64(touch.sql, 2, QDateTime::currentMSecsSinceEpoch()) != SQLITE_OK
        || !touch.bind(3, note.id) || !touch.bind(4, note.revision))
        return unavailable();
    const int status = sqlite3_step(touch.sql);
    if (status != SQLITE_ROW)
        return status == SQLITE_DONE ? conflict() : unavailable();
    updated = sqlite3_column_int64(touch.sql, 0);
    if (sqlite3_step(touch.sql) != SQLITE_DONE)
        return unavailable();
    if (change.kind == ImageChange::Add) {
        if (const auto error = insertImages(note, change.images); !error.isEmpty())
            return error;
    } else {
        Statement current(db_, "SELECT d.ordinal,d.caption FROM note_images i"
                               " JOIN note_image_details d ON d.image=i.id WHERE i.note=? AND i.id=?");
        if (!current.bind(1, note.id) || !current.bind(2, change.imageId))
            return unavailable();
        if (sqlite3_step(current.sql) != SQLITE_ROW)
            return tr("This image is unavailable. Reopen the note and try again.");
        const auto from = sqlite3_column_int(current.sql, 0);
        const auto caption = current.text(1);
        if (sqlite3_step(current.sql) != SQLITE_DONE || from < 0 || from >= note.localImageCount)
            return unavailable();
        if (change.kind == ImageChange::Remove) {
            Statement erase(db_, "DELETE FROM note_images WHERE note=? AND id=?");
            Statement closeGap(db_, "UPDATE note_image_details SET ordinal=ordinal-1"
                                   " WHERE image IN (SELECT id FROM note_images WHERE note=?) AND ordinal>?");
            if (!erase.run({note.id, change.imageId}) || sqlite3_changes(db_) != 1
                || !closeGap.run({note.id, QString::number(from)}) || sqlite3_changes(db_) != note.localImageCount - from - 1)
                return unavailable();
            --note.localImageCount;
        } else if (change.kind == ImageChange::Move) {
            const auto to = change.toIndex;
            if (to < 0 || to >= note.localImageCount)
                return tr("Choose a position within this note.");
            if (from == to)
                return {}; // Roll back the provisional revision on a no-op.
            Statement move(db_, "UPDATE note_image_details SET ordinal=CASE WHEN image=? THEN ? ELSE ordinal+? END"
                               " WHERE image IN (SELECT id FROM note_images WHERE note=?) AND ordinal BETWEEN ? AND ?");
            if (!move.run({change.imageId, QString::number(to), QString::number(from < to ? -1 : 1), note.id,
                           QString::number(qMin(from, to)), QString::number(qMax(from, to))})
                || sqlite3_changes(db_) != qAbs(from - to) + 1)
                return unavailable();
        } else {
            if (caption == change.caption)
                return {};
            Statement update(db_, "UPDATE note_image_details SET caption=? WHERE image=?");
            if (!update.run({change.caption, change.imageId}) || sqlite3_changes(db_) != 1)
                return unavailable();
        }
    }
    if (!transaction.commit())
        return unavailable();
    note.revision = next;
    return {};
}

QString NoteLibrary::insertImages(Note &note, const QList<Image> &images)
{
    Statement usage(db_, "SELECT coalesce(sum(length(bytes)),0) FROM note_images WHERE note=?");
    if (!usage.bind(1, note.id) || sqlite3_step(usage.sql) != SQLITE_ROW)
        return unavailable();
    auto total = sqlite3_column_int64(usage.sql, 0);
    for (const auto &image : images)
        total += image.bytes.size();
    if (note.localImageCount + images.size() > maxImages || total > maxTotalImageBytes)
        return tr("A note can hold up to 16 images totaling 32 MiB.");
    Statement insert(db_, "INSERT INTO note_images(note,id,mime_type,bytes) VALUES(?,?,?,?)");
    Statement details(db_, "INSERT INTO note_image_details(image,ordinal,caption) VALUES(?,?,?)");
    for (const auto &image : images) {
        if (!insert.bind(1, note.id) || !insert.bind(2, image.id) || !insert.bind(3, image.mimeType)
            || sqlite3_bind_blob(insert.sql, 4, image.bytes.constData(), image.bytes.size(), SQLITE_TRANSIENT) != SQLITE_OK
            || sqlite3_step(insert.sql) != SQLITE_DONE || sqlite3_reset(insert.sql) != SQLITE_OK
            || !details.run({image.id, QString::number(note.localImageCount), image.caption.trimmed()})
            || sqlite3_reset(details.sql) != SQLITE_OK)
            return unavailable();
        ++note.localImageCount;
    }
    return {};
}

QByteArray NoteLibrary::originalMessage(const QString &id, const QString &revision) const
{
    if (!db_)
        return {};
    Statement source(db_, "SELECT mime FROM note_originals JOIN notes USING(id) WHERE id=? AND revision=?");
    if (!source.bind(1, id) || !source.bind(2, revision) || sqlite3_step(source.sql) != SQLITE_ROW)
        return {};
    const auto *data = static_cast<const char *>(sqlite3_column_blob(source.sql, 0));
    const int size = sqlite3_column_bytes(source.sql, 0);
    if (!data || size <= 0 || size > maxOriginalBytes)
        return {};
    return {data, size};
}

bool NoteLibrary::exportOriginal(const QString &id, const QString &revision, const QUrl &file)
{
    const auto bytes = originalMessage(id, revision);
    if (bytes.isEmpty())
        return fail(tr("The original changed or is unavailable. Reopen this note and try again."));
    if (const auto error = TextDocument::saveOriginalMessage(file, bytes); !error.isEmpty())
        return fail(error);
    clearError();
    return true;
}

void NoteLibrary::replaceRow(const QString &id, const Row *replacement, const QString &text)
{
    const auto filter = query_.trimmed();
    if (replacement && !filter.isEmpty() && !replacement->title.contains(filter, Qt::CaseInsensitive)
        && !text.contains(filter, Qt::CaseInsensitive))
        replacement = nullptr;

    // An autosave only changes one entry, even with an active body search.
    int old = -1;
    int next = 0;
    for (int i = 0; i < count(); ++i) {
        const auto &row = rows_.at(i);
        if (row.id == id) {
            if (replacement && replacement->revision == row.revision)
                return;
            old = i;
        } else if (replacement && (row.pinned != replacement->pinned ? row.pinned : row.updated > replacement->updated)) {
            ++next;
        }
    }
    if (old == next && replacement) {
        rows_[old] = *replacement;
        emit dataChanged(index(old), index(old));
        return;
    }
    const int previous = count();
    if (old >= 0) {
        beginRemoveRows({}, old, old);
        rows_.removeAt(old);
        endRemoveRows();
    }
    if (replacement) {
        beginInsertRows({}, next, next);
        rows_.insert(next, *replacement);
        endInsertRows();
    }
    if (count() != previous)
        emit countChanged();
}

} // namespace HyprShelld
