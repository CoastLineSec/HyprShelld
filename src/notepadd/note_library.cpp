#include "note_library.h"

#include "state_directory.h"

#include <QDateTime>
#include <QFile>
#include <QStringDecoder>
#include <QUuid>

#include <sqlite3.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr auto filename = "notes.sqlite3";
constexpr int maxBytes = 2 * 1024 * 1024;

enum Role { Id = Qt::UserRole + 1, Title, Preview, Pinned, Revision, Updated };

QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString unavailable()
{
    return NoteLibrary::tr("Cannot access local notes. Check storage permissions and free space, then try again.");
}

QString conflict()
{
    return NoteLibrary::tr("This note changed or was deleted elsewhere. Save your changes as a new note.");
}

bool validTitle(const QString &title)
{
    if (title.isEmpty() || title.size() > 120 || title.trimmed() != title || !title.isValidUtf16())
        return false;
    for (const auto ch : title) {
        if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
            return false;
    }
    return true;
}

bool validText(const QString &text)
{
    if (text.size() > maxBytes || !text.isValidUtf16())
        return false;
    for (const auto ch : text) {
        if (ch == QChar::ParagraphSeparator || (ch.category() == QChar::Other_Control && ch != u'\n' && ch != u'\t'))
            return false;
    }
    return true;
}

QString previewOf(const QString &text)
{
    auto preview = text.left(160);
    if (!preview.isEmpty() && preview.back().isHighSurrogate())
        preview.chop(1);
    return preview.simplified();
}

struct Statement {
    sqlite3_stmt *sql = nullptr;
    Statement(sqlite3 *db, const char *query)
    {
        if (db)
            sqlite3_prepare_v2(db, query, -1, &sql, nullptr);
    }
    Q_DISABLE_COPY_MOVE(Statement)
    ~Statement() { sqlite3_finalize(sql); }

    bool bind(int index, const QByteArray &value)
    {
        return sql && sqlite3_bind_text(sql, index, value.constData(), value.size(), SQLITE_TRANSIENT) == SQLITE_OK;
    }

    QString text(int column) const
    {
        const auto *data = reinterpret_cast<const char *>(sqlite3_column_text(sql, column));
        if (!data)
            return {};
        // Preserve an initial U+FEFF typed into the editor as part of the note.
        QStringDecoder decoder(QStringDecoder::Utf8,
            QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
        const QString value = decoder.decode(QByteArrayView(data, sqlite3_column_bytes(sql, column)));
        return decoder.hasError() ? QString{} : value;
    }
};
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
            {Revision, "revision"}, {Updated, "updated"}};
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
        sqlite3_limit(db_, SQLITE_LIMIT_LENGTH, maxBytes + 2048);
        if (sqlite3_exec(db_, R"SQL(
            PRAGMA trusted_schema=OFF;
            PRAGMA journal_mode=DELETE;
            PRAGMA synchronous=FULL;
            PRAGMA secure_delete=ON;
            CREATE TABLE IF NOT EXISTS notes(
                id TEXT PRIMARY KEY, title TEXT NOT NULL, preview TEXT NOT NULL,
                revision TEXT NOT NULL, pinned INTEGER NOT NULL CHECK(pinned IN (0,1)),
                updated INTEGER NOT NULL, body TEXT NOT NULL
            ) STRICT;
            CREATE INDEX IF NOT EXISTS notes_order ON notes(pinned, updated);
        )SQL", nullptr, nullptr, nullptr) == SQLITE_OK && refresh()) {
            emit availableChanged();
            return true;
        }
    }
    sqlite3_close(db_);
    db_ = nullptr;
    return fail(unavailable());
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
    Statement rows(db_, "SELECT id,title,preview,revision,pinned,updated,CASE WHEN ? THEN body END"
                        " FROM notes ORDER BY pinned DESC, updated DESC, rowid DESC");
    if (!rows.sql || sqlite3_bind_int(rows.sql, 1, !filter.isEmpty()) != SQLITE_OK)
        return fail(unavailable());

    QList<Row> results;
    int status;
    while ((status = sqlite3_step(rows.sql)) == SQLITE_ROW) {
        Row row{rows.text(0), rows.text(1), rows.text(2), rows.text(3),
                sqlite3_column_int(rows.sql, 4) != 0, sqlite3_column_int64(rows.sql, 5)};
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
    Statement row(db_, "SELECT title,body,revision,pinned,updated FROM notes WHERE id=?");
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
    Note note{id, row.text(0), row.text(1), row.text(2), sqlite3_column_int(row.sql, 3) != 0};
    if (!validTitle(note.title) || !validText(note.text) || sqlite3_column_bytes(row.sql, 1) > maxBytes
        || QUuid::fromString(note.revision).isNull() || (note.text.isNull() && sqlite3_column_bytes(row.sql, 1))) {
        fail(tr("This note is damaged or contains unsupported text."));
        return {};
    }
    // Another session may have changed a closed note since the list was loaded.
    Row fresh{id, note.title, previewOf(note.text), note.revision, note.pinned, sqlite3_column_int64(row.sql, 4)};
    replaceRow(id, &fresh, note.text);
    clearError();
    return note;
}

std::optional<NoteLibrary::Note> NoteLibrary::create(const QString &title, const QString &text)
{
    return write({newId(), title, text, {}, false}, true);
}

std::optional<NoteLibrary::Note> NoteLibrary::update(const Note &note)
{
    return write(note, false);
}

std::optional<NoteLibrary::Note> NoteLibrary::write(Note note, bool creating)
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
    Row row{note.id, note.title, previewOf(note.text), newId(), note.pinned, QDateTime::currentMSecsSinceEpoch()};
    Statement save(db_, creating
        ? "INSERT INTO notes(title,preview,revision,pinned,updated,body,id) VALUES(?,?,?,?,?,?,?)"
        : "UPDATE notes SET title=?,preview=?,revision=?,pinned=?,updated=?,body=? WHERE id=? AND revision=?");
    if (!save.bind(1, row.title.toUtf8()) || !save.bind(2, row.preview.toUtf8()) || !save.bind(3, row.revision.toUtf8())
        || sqlite3_bind_int(save.sql, 4, row.pinned) != SQLITE_OK
        || sqlite3_bind_int64(save.sql, 5, row.updated) != SQLITE_OK || !save.bind(6, body)
        || !save.bind(7, note.id.toUtf8()) || (!creating && !save.bind(8, note.revision.toUtf8()))
        || sqlite3_step(save.sql) != SQLITE_DONE) {
        fail(unavailable());
        return {};
    }
    if (sqlite3_changes(db_) != 1) {
        refresh();
        fail(conflict());
        return {};
    }
    note.revision = row.revision;
    replaceRow(note.id, &row, note.text);
    clearError();
    return note;
}

bool NoteLibrary::remove(const QString &id, const QString &revision)
{
    Statement erase(db_, "DELETE FROM notes WHERE id=? AND revision=?");
    if (!erase.bind(1, id.toUtf8()) || !erase.bind(2, revision.toUtf8()) || sqlite3_step(erase.sql) != SQLITE_DONE)
        return fail(unavailable());
    if (sqlite3_changes(db_) != 1) {
        refresh();
        return fail(conflict());
    }
    replaceRow(id, nullptr);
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
