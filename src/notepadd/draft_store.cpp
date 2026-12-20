#include "draft_store.h"

#include "files/local_filesystem.h"
#include "files/secret_paths.h"
#include "text_document.h"
#include "state_directory.h"

#include <QCryptographicHash>
#include <QDir>
#include <QScopeGuard>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sqlite3.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr auto filename = "drafts.sqlite3";

bool privateDatabase(int directory)
{
    const int fd = ::openat(directory, filename, O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    if (fd < 0)
        return false;
    struct stat st{};
    const bool ok = !::fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_nlink == 1
        && st.st_uid == ::geteuid() && !(st.st_mode & 0077) && localFilesystem(fd);
    ::close(fd);
    return ok;
}

QByteArray checksum(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

struct Statement {
    sqlite3_stmt *sql = nullptr;
    ~Statement() { sqlite3_finalize(sql); }
    bool prepare(sqlite3 *db, const char *query)
    {
        return sqlite3_prepare_v2(db, query, -1, &sql, nullptr) == SQLITE_OK;
    }
    QByteArray bytes(int column) const
    {
        const auto *data = static_cast<const char *>(sqlite3_column_blob(sql, column));
        return QByteArray(data, sqlite3_column_bytes(sql, column));
    }
};
} // namespace

DraftStore::~DraftStore()
{
    close();
}

void DraftStore::close()
{
    sqlite3_close(db_);
    db_ = nullptr;
    if (directory_ >= 0)
        ::close(directory_);
    directory_ = -1;
}

QString DraftStore::directoryPath()
{
    return notepaddStateDirectory();
}

bool DraftStore::open(Records &records, bool &enabled, qint64 &selected)
{
    if (isOpen())
        return false;
    const auto path = directoryPath();
    if (path.isEmpty() || SecretPaths::protectedPath(path)
        || !QDir().mkpath(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return false;

    auto failure = qScopeGuard([this] { close(); });
    open_how how{};
    how.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC;
    how.resolve = RESOLVE_NO_SYMLINKS;
    directory_ = ::syscall(SYS_openat2, AT_FDCWD, QFile::encodeName(path).constData(), &how, sizeof how);
    struct stat st{};
    if (directory_ < 0 || ::fstat(directory_, &st) || st.st_uid != ::geteuid() || (st.st_mode & 0077)
        || !localFilesystem(directory_) || ::flock(directory_, LOCK_EX | LOCK_NB) || !privateDatabase(directory_))
        return false;

    const auto flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOFOLLOW;
    if (sqlite3_open_v2(QFile::encodeName(path + '/' + filename), &db_, flags, nullptr) != SQLITE_OK)
        return false;
    sqlite3_limit(db_, SQLITE_LIMIT_LENGTH, TextDocument::maxDraftBytes + 1024);
    if (sqlite3_exec(db_, "PRAGMA trusted_schema=OFF; PRAGMA journal_mode=DELETE;"
                         "PRAGMA synchronous=FULL; PRAGMA secure_delete=ON;"
                         "CREATE TABLE IF NOT EXISTS session (id INTEGER PRIMARY KEY CHECK(id=1),"
                         " enabled INTEGER NOT NULL, selected INTEGER NOT NULL);"
                         "INSERT OR IGNORE INTO session VALUES(1,1,0);"
                         "CREATE TABLE IF NOT EXISTS drafts (id INTEGER PRIMARY KEY, data BLOB NOT NULL,"
                         " checksum BLOB NOT NULL);", nullptr, nullptr, nullptr) != SQLITE_OK)
        return false;

    Statement settings, rows;
    if (!settings.prepare(db_, "SELECT enabled, selected FROM session WHERE id=1")
        || sqlite3_step(settings.sql) != SQLITE_ROW
        || !rows.prepare(db_, "SELECT id, data, checksum FROM drafts ORDER BY id"))
        return false;

    const bool active = sqlite3_column_int(settings.sql, 0) == 1;
    Records loaded;
    int result;
    while ((result = sqlite3_step(rows.sql)) == SQLITE_ROW) {
        const auto id = sqlite3_column_int64(rows.sql, 0);
        if (!active || id < 1 || id > INT_MAX || loaded.size() >= maxDrafts)
            return false;
        const auto bytes = rows.bytes(1);
        // Retain damaged records until the user explicitly clears recovery.
        loaded.insert(id, checksum(bytes) == rows.bytes(2) ? bytes : QByteArray{});
    }
    if (result != SQLITE_DONE)
        return false;
    records = std::move(loaded);
    selected = sqlite3_column_int64(settings.sql, 1);
    enabled = active;
    failure.dismiss();
    return true;
}

CodePreferences DraftStore::codePreferences() const
{
    Statement row;
    if (!db_ || !row.prepare(db_, "SELECT width, spaces, autoindent FROM code WHERE id=1")
        || sqlite3_step(row.sql) != SQLITE_ROW)
        return {};
    const int width = sqlite3_column_int(row.sql, 0);
    if (width < 1 || width > 8)
        return {};
    return {width, sqlite3_column_int(row.sql, 1) != 0, sqlite3_column_int(row.sql, 2) != 0};
}

bool DraftStore::setCodePreferences(CodePreferences prefs)
{
    // Keep preferences independent of draft retention and older databases.
    Statement row;
    return db_ && prefs.width >= 1 && prefs.width <= 8
        && sqlite3_exec(db_, "CREATE TABLE IF NOT EXISTS code (id INTEGER PRIMARY KEY CHECK(id=1),"
                             "width INTEGER NOT NULL, spaces INTEGER NOT NULL, autoindent INTEGER NOT NULL)",
                        nullptr, nullptr, nullptr) == SQLITE_OK
        && row.prepare(db_, "INSERT OR REPLACE INTO code VALUES(1,?,?,?)")
        && sqlite3_bind_int(row.sql, 1, prefs.width) == SQLITE_OK
        && sqlite3_bind_int(row.sql, 2, prefs.spaces) == SQLITE_OK
        && sqlite3_bind_int(row.sql, 3, prefs.autoIndent) == SQLITE_OK
        && sqlite3_step(row.sql) == SQLITE_DONE;
}

bool DraftStore::commit(const Records &changes, bool enabled, qint64 selected)
{
    if (!db_ || sqlite3_exec(db_, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) != SQLITE_OK)
        return false;
    auto rollback = qScopeGuard([this] { sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr); });
    Statement settings;
    if (!settings.prepare(db_, "UPDATE session SET enabled=?, selected=? WHERE id=1")
        || sqlite3_bind_int(settings.sql, 1, enabled) != SQLITE_OK
        || sqlite3_bind_int64(settings.sql, 2, selected) != SQLITE_OK
        || sqlite3_step(settings.sql) != SQLITE_DONE || sqlite3_changes(db_) != 1)
        return false;
    if (!enabled && sqlite3_exec(db_, "DELETE FROM drafts", nullptr, nullptr, nullptr) != SQLITE_OK)
        return false;
    for (const auto &[id, data] : changes.asKeyValueRange()) {
        Statement row;
        if (!enabled || id < 1 || id > INT_MAX || data.size() > TextDocument::maxDraftBytes
            || !row.prepare(db_, data.isEmpty() ? "DELETE FROM drafts WHERE id=?"
                                                : "INSERT OR REPLACE INTO drafts VALUES(?,?,?)")
            || sqlite3_bind_int64(row.sql, 1, id) != SQLITE_OK)
            return false;
        if (!data.isEmpty()) {
            const auto digest = checksum(data);
            if (sqlite3_bind_blob(row.sql, 2, data.constData(), data.size(), SQLITE_STATIC) != SQLITE_OK
                || sqlite3_bind_blob(row.sql, 3, digest.constData(), digest.size(), SQLITE_TRANSIENT) != SQLITE_OK)
                return false;
        }
        if (sqlite3_step(row.sql) != SQLITE_DONE)
            return false;
    }
    if (sqlite3_exec(db_, "COMMIT", nullptr, nullptr, nullptr) != SQLITE_OK)
        return false;
    rollback.dismiss();
    return true;
}

} // namespace HyprShelld
