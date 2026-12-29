#include "note_versions.h"

#include "note_storage.h"

#include <QDateTime>

#include <algorithm>

namespace HyprShelld::NoteVersions {
using namespace NoteStorage;

bool migrate(sqlite3 *db)
{
    // Keep an exact payload total as versions come and go, including foreign
    // key cascades. Counting database pages would also charge active notes
    // and free space that SQLite can reuse.
    return db && sqlite3_exec(db, R"SQL(
        CREATE TABLE version_settings(
            id INTEGER PRIMARY KEY CHECK(id=1),
            enabled INTEGER NOT NULL CHECK(enabled IN (0,1)),
            days INTEGER NOT NULL CHECK(days BETWEEN 1 AND 365),
            mib INTEGER NOT NULL CHECK(mib BETWEEN 64 AND 2048),
            per_note INTEGER NOT NULL CHECK(per_note BETWEEN 1 AND 500),
            used INTEGER NOT NULL CHECK(used>=0)
        ) STRICT;
        INSERT INTO version_settings VALUES(1,1,30,128,100,0);
        CREATE TABLE note_versions(
            seq INTEGER PRIMARY KEY,
            note TEXT NOT NULL REFERENCES notes(id) ON DELETE CASCADE,
            revision TEXT NOT NULL,
            saved_at INTEGER NOT NULL,
            title TEXT NOT NULL,
            picture_count INTEGER NOT NULL CHECK(picture_count BETWEEN 0 AND 16),
            body TEXT NOT NULL,
            size INTEGER AS (24+octet_length(note)+octet_length(revision)+octet_length(title)+octet_length(body)) STORED,
            UNIQUE(note,revision)
        ) STRICT;
        CREATE INDEX note_versions_order ON note_versions(note,seq);
        CREATE INDEX note_versions_age ON note_versions(saved_at);
        CREATE TABLE version_blobs(
            image TEXT PRIMARY KEY,
            mime_type TEXT NOT NULL CHECK(mime_type IN ('image/png','image/jpeg','image/webp')),
            bytes BLOB NOT NULL CHECK(length(bytes) BETWEEN 1 AND 8388608),
            size INTEGER AS (octet_length(image)+octet_length(mime_type)+length(bytes)) STORED
        ) STRICT;
        CREATE TABLE version_images(
            version INTEGER NOT NULL REFERENCES note_versions(seq) ON DELETE CASCADE,
            image TEXT NOT NULL REFERENCES version_blobs(image),
            ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 15),
            caption TEXT NOT NULL,
            size INTEGER AS (16+octet_length(image)+octet_length(caption)) STORED,
            PRIMARY KEY(version,ordinal), UNIQUE(image,version)
        ) STRICT;

        CREATE TRIGGER version_image_identity BEFORE INSERT ON note_images
        WHEN EXISTS(SELECT 1 FROM version_blobs WHERE image=NEW.id
            AND (mime_type!=NEW.mime_type OR bytes!=NEW.bytes))
        BEGIN
            SELECT RAISE(ABORT,'An image ID cannot refer to different content');
        END;
        CREATE TRIGGER version_added AFTER INSERT ON note_versions BEGIN
            UPDATE version_settings SET used=used+NEW.size;
        END;
        CREATE TRIGGER version_removed AFTER DELETE ON note_versions BEGIN
            UPDATE version_settings SET used=used-OLD.size;
        END;
        CREATE TRIGGER version_blob_added AFTER INSERT ON version_blobs BEGIN
            UPDATE version_settings SET used=used+NEW.size;
        END;
        CREATE TRIGGER version_blob_removed AFTER DELETE ON version_blobs BEGIN
            UPDATE version_settings SET used=used-OLD.size;
        END;
        CREATE TRIGGER version_image_added AFTER INSERT ON version_images BEGIN
            UPDATE version_settings SET used=used+NEW.size;
        END;
        CREATE TRIGGER version_image_removed AFTER DELETE ON version_images BEGIN
            UPDATE version_settings SET used=used-OLD.size;
            DELETE FROM version_blobs WHERE image=OLD.image
                AND NOT EXISTS(SELECT 1 FROM version_images WHERE image=OLD.image);
        END;
    )SQL", nullptr, nullptr, nullptr) == SQLITE_OK;
}

std::optional<Limits> limits(sqlite3 *db)
{
    Statement query(db, "SELECT enabled,days,mib,per_note FROM version_settings WHERE id=1");
    if (!query.sql || sqlite3_step(query.sql) != SQLITE_ROW)
        return {};
    return Limits{sqlite3_column_int(query.sql, 0) != 0, sqlite3_column_int(query.sql, 1),
                  sqlite3_column_int(query.sql, 2), sqlite3_column_int(query.sql, 3)};
}

qint64 usage(sqlite3 *db)
{
    Statement query(db, "SELECT used FROM version_settings WHERE id=1");
    if (!query.sql || sqlite3_step(query.sql) != SQLITE_ROW)
        return -1;
    return sqlite3_column_int64(query.sql, 0);
}

namespace {
qint64 cutoff(const Limits &settings)
{
    return QDateTime::currentMSecsSinceEpoch() - settings.days * 86'400'000LL;
}

bool trim(sqlite3 *db, const Limits &settings)
{
    if (!settings.enabled)
        return Statement(db, "DELETE FROM note_versions").run() && usage(db) == 0;
    Statement expire(db, "DELETE FROM note_versions WHERE saved_at<=?");
    if (!expire.sql || sqlite3_bind_int64(expire.sql, 1, cutoff(settings)) != SQLITE_OK
        || sqlite3_step(expire.sql) != SQLITE_DONE)
        return false;

    // Age uses wall time, but insertion order remains stable if the clock
    // changes. An image only frees space when the last reference is removed.
    const auto cap = settings.mib * 1024LL * 1024;
    Statement used(db, "SELECT used FROM version_settings WHERE id=1");
    Statement evict(db, "DELETE FROM note_versions WHERE seq=(SELECT min(seq) FROM note_versions)");
    while (used.sql && sqlite3_step(used.sql) == SQLITE_ROW) {
        const auto bytes = sqlite3_column_int64(used.sql, 0);
        if (bytes <= cap)
            return true;
        if (sqlite3_reset(used.sql) != SQLITE_OK || !evict.run() || sqlite3_changes(db) != 1
            || sqlite3_reset(evict.sql) != SQLITE_OK)
            return false;
    }
    return false;
}

bool validImage(const QString &id, const QString &caption)
{
    const QUuid uuid(id);
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id
        && NoteLibrary::validCaption(caption) && caption.trimmed() == caption;
}

bool validContent(const QString &title, const QString &text, int bytes)
{
    return validTitle(title) && bytes <= maxBytes && (!text.isNull() || !bytes) && validText(text);
}

bool saveImages(sqlite3 *db, const QString &id, qint64 seq, int count)
{
    // Each image has immutable bytes. Only the caption and its position
    // need copying on a later save of the same note.
    Statement blobs(db, "INSERT INTO version_blobs(image,mime_type,bytes)"
                        " SELECT id,mime_type,bytes FROM note_images i WHERE note=?"
                        " AND NOT EXISTS(SELECT 1 FROM version_blobs WHERE image=i.id)");
    if (!blobs.run({id}))
        return false;
    Statement links(db, R"SQL(
        INSERT INTO version_images(version,image,ordinal,caption)
        SELECT ?,i.id,d.ordinal,d.caption FROM note_images i JOIN note_image_details d ON d.image=i.id
        WHERE i.note=? AND d.ordinal<? RETURNING image,caption
    )SQL");
    if (!links.sql || sqlite3_bind_int64(links.sql, 1, seq) != SQLITE_OK || !links.bind(2, id)
        || sqlite3_bind_int(links.sql, 3, count) != SQLITE_OK)
        return false;
    for (int i = 0; i < count; ++i) {
        if (sqlite3_step(links.sql) != SQLITE_ROW)
            return false;
        const auto caption = links.text(1);
        if (!validImage(links.text(0), caption) || (caption.isNull() && sqlite3_column_bytes(links.sql, 1)))
            return false;
    }
    return sqlite3_step(links.sql) == SQLITE_DONE;
}
} // namespace

bool configure(sqlite3 *db, const Limits &settings)
{
    Statement update(db, "UPDATE version_settings SET enabled=?,days=?,mib=?,per_note=? WHERE id=1");
    if (!update.sql || sqlite3_bind_int(update.sql, 1, settings.enabled) != SQLITE_OK
        || sqlite3_bind_int(update.sql, 2, settings.days) != SQLITE_OK
        || sqlite3_bind_int(update.sql, 3, settings.mib) != SQLITE_OK
        || sqlite3_bind_int(update.sql, 4, settings.count) != SQLITE_OK
        || sqlite3_step(update.sql) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return false;
    if (settings.enabled) {
        Statement reduce(db, R"SQL(
            DELETE FROM note_versions WHERE seq IN (
                SELECT seq FROM (
                    SELECT seq,row_number() OVER (PARTITION BY note ORDER BY seq DESC) AS position
                    FROM note_versions
                ) WHERE position>?
            )
        )SQL");
        if (!reduce.sql || sqlite3_bind_int(reduce.sql, 1, settings.count) != SQLITE_OK
            || sqlite3_step(reduce.sql) != SQLITE_DONE)
            return false;
    }
    return trim(db, settings);
}

bool prune(sqlite3 *db)
{
    const auto settings = limits(db);
    return settings && trim(db, *settings);
}

// Called inside the local edit transaction, only when the exact replaced
// revision came from an autosave by this tab. Never rely on an in-memory
// timestamp: history limits or another window can remove the last version.
std::optional<qsizetype> typingContinuation(sqlite3 *db, const NoteLibrary::Note &edit, qsizetype removed)
{
    Statement row(db, R"SQL(
        SELECT v.saved_at,v.title,v.body,n.body FROM note_versions v JOIN notes n ON n.id=v.note
        WHERE v.note=? AND n.revision=? AND n.title=? ORDER BY v.seq DESC LIMIT 1
    )SQL");
    if (!row.bind(1, edit.id) || !row.bind(2, edit.revision) || !row.bind(3, edit.title)
        || sqlite3_step(row.sql) != SQLITE_ROW)
        return {};
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto saved = sqlite3_column_int64(row.sql, 0);
    if (saved > now || saved < now - 5 * 60 * 1000)
        return {};
    const auto version = row.text(2);
    const auto previous = row.text(3);
    if (!validContent(row.text(1), version, sqlite3_column_bytes(row.sql, 2))
        || !validContent(edit.title, previous, sqlite3_column_bytes(row.sql, 3)))
        return {};

    const QStringView old(previous), next(edit.text);
    qsizetype start = 0;
    while (start < old.size() && start < next.size() && old[start] == next[start])
        ++start;
    if (start < old.size() && old[start].isLowSurrogate()) --start;
    auto end = old.size(), nextEnd = next.size();
    while (end > start && nextEnd > start && old[end - 1] == next[nextEnd - 1]) {
        --end;
        --nextEnd;
    }
    if (end < old.size() && old[end].isLowSurrogate()) ++end;
    const auto piece = old.sliced(start, end - start);
    // Count Unicode characters, not the two halves of a surrogate pair.
    const auto characters = [](QStringView text) {
        return std::count_if(text.begin(), text.end(), [](QChar c) { return !c.isLowSurrogate(); });
    };
    const auto count = characters(piece);
    if (count < 16 || !version.contains(piece))
        removed += count;
    const auto limit = previous.size() >= 400 ? 100 : std::clamp<qsizetype>((characters(previous) + 1) / 2, 20, 100);
    return removed < limit ? std::optional(removed) : std::nullopt;
}

bool capture(sqlite3 *db, const QString &id, const QString &revision)
{
    const auto settings = limits(db);
    if (!settings)
        return false;
    if (!settings->enabled)
        return true;
    Statement save(db, R"SQL(
        INSERT INTO note_versions(note,revision,saved_at,title,body,picture_count)
        SELECT id,revision,?,title,body,(SELECT count(*) FROM note_images WHERE note=n.id
                                       HAVING coalesce(sum(length(bytes)),0)<=?)
        FROM notes n WHERE id=? AND revision=? AND collection='' AND deleted_at=0
            AND remote='' AND state='' AND readonly=0
        RETURNING seq,picture_count,title,body
    )SQL");
    if (!save.sql || sqlite3_bind_int64(save.sql, 1, QDateTime::currentMSecsSinceEpoch()) != SQLITE_OK
        || sqlite3_bind_int(save.sql, 2, NoteLibrary::maxTotalImageBytes) != SQLITE_OK
        || !save.bind(3, id) || !save.bind(4, revision) || sqlite3_step(save.sql) != SQLITE_ROW
        || !validContent(save.text(2), save.text(3), sqlite3_column_bytes(save.sql, 3)))
        return false;
    const auto seq = sqlite3_column_int64(save.sql, 0);
    const int count = sqlite3_column_int(save.sql, 1);
    if (sqlite3_step(save.sql) != SQLITE_DONE || (count && !saveImages(db, id, seq, count)))
        return false;
    Statement reduce(db, "DELETE FROM note_versions WHERE seq IN"
                         " (SELECT seq FROM note_versions WHERE note=? ORDER BY seq DESC LIMIT -1 OFFSET ?)");
    return reduce.bind(1, id) && sqlite3_bind_int(reduce.sql, 2, settings->count) == SQLITE_OK
        && sqlite3_step(reduce.sql) == SQLITE_DONE && trim(db, *settings);
}

std::optional<QVariantList> list(sqlite3 *db, const QString &id)
{
    const auto settings = limits(db);
    Statement rows(db, R"SQL(
        SELECT v.revision,v.title,v.saved_at,v.picture_count FROM note_versions v
        JOIN notes n ON n.id=v.note WHERE v.note=? AND v.saved_at>? AND n.collection=''
            AND n.deleted_at=0 AND n.remote='' AND n.state='' AND n.readonly=0
        ORDER BY v.seq DESC
    )SQL");
    if (!settings || !rows.bind(1, id) || sqlite3_bind_int64(rows.sql, 2, cutoff(*settings)) != SQLITE_OK)
        return {};
    QVariantList result;
    int status;
    while ((status = sqlite3_step(rows.sql)) == SQLITE_ROW) {
        result.append(QVariantMap{
            {"revision", rows.text(0)}, {"title", rows.text(1)}, {"savedAt", sqlite3_column_int64(rows.sql, 2)},
            {"pictureCount", sqlite3_column_int(rows.sql, 3)}
        });
    }
    if (status != SQLITE_DONE)
        return {};
    return result;
}

std::optional<Snapshot> read(sqlite3 *db, const QString &id, const QString &revision)
{
    const auto settings = limits(db);
    Statement row(db, R"SQL(
        SELECT v.seq,v.title,v.body,v.picture_count FROM note_versions v JOIN notes n ON n.id=v.note
        WHERE v.note=? AND v.revision=? AND v.saved_at>? AND n.collection='' AND n.deleted_at=0
            AND n.remote='' AND n.state='' AND n.readonly=0
    )SQL");
    if (!settings || !settings->enabled || !row.bind(1, id) || !row.bind(2, revision)
        || sqlite3_bind_int64(row.sql, 3, cutoff(*settings)) != SQLITE_OK || sqlite3_step(row.sql) != SQLITE_ROW)
        return {};
    Snapshot result{row.text(1), row.text(2), {}};
    const int count = sqlite3_column_int(row.sql, 3);
    if (!validContent(result.title, result.text, sqlite3_column_bytes(row.sql, 2))
        || count < 0 || count > NoteLibrary::maxImages)
        return {};

    Statement images(db, R"SQL(
        SELECT b.image,b.bytes,b.mime_type,i.ordinal,i.caption FROM version_images i
        JOIN version_blobs b ON i.image=b.image WHERE i.version=? ORDER BY i.ordinal
    )SQL");
    if (!images.sql || sqlite3_bind_int64(images.sql, 1, sqlite3_column_int64(row.sql, 0)) != SQLITE_OK)
        return {};
    int total = 0, status;
    while ((status = sqlite3_step(images.sql)) == SQLITE_ROW) {
        const auto image = images.text(0);
        const auto *data = static_cast<const char *>(sqlite3_column_blob(images.sql, 1));
        const int size = sqlite3_column_bytes(images.sql, 1);
        const auto type = images.text(2).toUtf8();
        const auto caption = images.text(4);
        if (!data || size <= 0 || size > NoteLibrary::maxImageBytes || size > NoteLibrary::maxTotalImageBytes - total
            || !validImage(image, caption) || (caption.isNull() && sqlite3_column_bytes(images.sql, 4))
            || (type != "image/png" && type != "image/jpeg" && type != "image/webp")
            || sqlite3_column_int(images.sql, 3) != result.images.size() || result.images.size() >= count)
            return {};
        result.images.append({image, QByteArray(data, size), type, caption});
        total += size;
    }
    if (status != SQLITE_DONE || result.images.size() != count)
        return {};
    return result;
}

} // namespace HyprShelld::NoteVersions
