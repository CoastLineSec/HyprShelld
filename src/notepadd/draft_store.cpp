#include "draft_store.h"

#include "text_document.h"
#include "state_directory.h"

#include <QCryptographicHash>
#include <QRegularExpression>
#include <QScopeGuard>

#include <sqlite3.h>
#include <sys/file.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr auto filename = "drafts.sqlite3";

QByteArray checksum(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

bool validDictionaryTag(const QString &language)
{
    static const QRegularExpression tag(QStringLiteral(R"(\A[A-Za-z][A-Za-z0-9_-]{0,63}\z)"));
    return language.isEmpty() || (language.size() <= 64 && tag.match(language).hasMatch());
}

bool validAppearance(const QString &family, qint64 size, qint64 spacing)
{
    if (size < EditorAppearance::minSize || size > EditorAppearance::maxSize
        || spacing < EditorAppearance::minSpacing || spacing > EditorAppearance::maxSpacing
        || family.size() > EditorAppearance::maxFamilyLength || !family.isValidUtf16() || family != family.trimmed())
        return false;
    for (const auto ch : family) {
        if (ch.category() == QChar::Other_Control || ch.category() == QChar::Other_Format
            || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
            return false;
    }
    return true;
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
    auto failure = qScopeGuard([this] { close(); });
    directory_ = openPrivateDatabase(path, filename);
    if (directory_ < 0 || ::flock(directory_, LOCK_EX | LOCK_NB))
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

StatisticsPreferences DraftStore::statisticsPreferences() const
{
    Statement row;
    if (!db_ || !row.prepare(db_, "SELECT words, characters, lines, paragraphs, reading_time, wpm"
                                 " FROM statistics WHERE id=1")
        || sqlite3_step(row.sql) != SQLITE_ROW)
        return {};
    for (int i = 0; i < 6; ++i) {
        if (sqlite3_column_type(row.sql, i) != SQLITE_INTEGER)
            return {};
        const auto value = sqlite3_column_int64(row.sql, i);
        if (i < 5 && value != 0 && value != 1)
            return {};
    }
    const auto speed = sqlite3_column_int64(row.sql, 5);
    if (speed < StatisticsPreferences::minWordsPerMinute || speed > StatisticsPreferences::maxWordsPerMinute)
        return {};
    return {sqlite3_column_int(row.sql, 0) != 0, sqlite3_column_int(row.sql, 1) != 0,
            sqlite3_column_int(row.sql, 2) != 0, sqlite3_column_int(row.sql, 3) != 0,
            sqlite3_column_int(row.sql, 4) != 0, int(speed)};
}

bool DraftStore::setStatisticsPreferences(StatisticsPreferences prefs)
{
    Statement row;
    return db_ && prefs.wordsPerMinute >= StatisticsPreferences::minWordsPerMinute
        && prefs.wordsPerMinute <= StatisticsPreferences::maxWordsPerMinute
        && sqlite3_exec(db_, "CREATE TABLE IF NOT EXISTS statistics (id INTEGER PRIMARY KEY CHECK(id=1),"
                             "words INTEGER NOT NULL, characters INTEGER NOT NULL, lines INTEGER NOT NULL,"
                             "paragraphs INTEGER NOT NULL, reading_time INTEGER NOT NULL, wpm INTEGER NOT NULL) STRICT",
                        nullptr, nullptr, nullptr) == SQLITE_OK
        && row.prepare(db_, "INSERT OR REPLACE INTO statistics VALUES(1,?,?,?,?,?,?)")
        && sqlite3_bind_int(row.sql, 1, prefs.words) == SQLITE_OK
        && sqlite3_bind_int(row.sql, 2, prefs.characters) == SQLITE_OK
        && sqlite3_bind_int(row.sql, 3, prefs.lines) == SQLITE_OK
        && sqlite3_bind_int(row.sql, 4, prefs.paragraphs) == SQLITE_OK
        && sqlite3_bind_int(row.sql, 5, prefs.readingTime) == SQLITE_OK
        && sqlite3_bind_int(row.sql, 6, prefs.wordsPerMinute) == SQLITE_OK
        && sqlite3_step(row.sql) == SQLITE_DONE;
}

SpellingPreferences DraftStore::spellingPreferences() const
{
    Statement row;
    if (!db_ || !row.prepare(db_, "SELECT enabled, code_mode, language FROM spelling"
                                 " WHERE id=1 AND enabled IN (0,1) AND code_mode IN (0,1)")
        || sqlite3_step(row.sql) != SQLITE_ROW || sqlite3_column_type(row.sql, 2) != SQLITE_TEXT
        || sqlite3_column_bytes(row.sql, 2) > 64)
        return {};
    const auto language = QString::fromLatin1(row.bytes(2));
    if (!validDictionaryTag(language))
        return {};
    return {sqlite3_column_int(row.sql, 0) != 0, sqlite3_column_int(row.sql, 1) != 0, language};
}

bool DraftStore::setSpellingPreferences(const SpellingPreferences &prefs)
{
    if (!db_ || !validDictionaryTag(prefs.language))
        return false;
    const auto language = prefs.language.toUtf8();
    Statement row;
    return sqlite3_exec(db_, "CREATE TABLE IF NOT EXISTS spelling (id INTEGER PRIMARY KEY CHECK(id=1),"
                             "enabled INTEGER NOT NULL, code_mode INTEGER NOT NULL, language TEXT NOT NULL) STRICT",
                        nullptr, nullptr, nullptr) == SQLITE_OK
        && row.prepare(db_, "INSERT OR REPLACE INTO spelling VALUES(1,?,?,?)")
        && sqlite3_bind_int(row.sql, 1, prefs.enabled) == SQLITE_OK
        && sqlite3_bind_int(row.sql, 2, prefs.codeMode) == SQLITE_OK
        && sqlite3_bind_text(row.sql, 3, language.constData(), language.size(), SQLITE_TRANSIENT) == SQLITE_OK
        && sqlite3_step(row.sql) == SQLITE_DONE;
}

AppearancePreferences DraftStore::appearancePreferences() const
{
    Statement row;
    if (!db_ || !row.prepare(db_, "SELECT family, size, spacing, wrap, code_family, code_size, code_spacing, code_wrap"
                                 " FROM appearance WHERE id=1")
        || sqlite3_step(row.sql) != SQLITE_ROW)
        return {};
    const auto read = [&](int column, EditorAppearance &mode) {
        if (sqlite3_column_type(row.sql, column) != SQLITE_TEXT
            || sqlite3_column_bytes(row.sql, column) > 3 * EditorAppearance::maxFamilyLength)
            return false;
        for (int i = 1; i <= 3; ++i) {
            if (sqlite3_column_type(row.sql, column + i) != SQLITE_INTEGER)
                return false;
        }
        const auto bytes = row.bytes(column);
        const auto family = QString::fromUtf8(bytes);
        const auto size = sqlite3_column_int64(row.sql, column + 1);
        const auto spacing = sqlite3_column_int64(row.sql, column + 2);
        const auto wrap = sqlite3_column_int64(row.sql, column + 3);
        if (!bytes.isValidUtf8() || !validAppearance(family, size, spacing) || (wrap != 0 && wrap != 1))
            return false;
        mode = {family, int(size), int(spacing), wrap != 0};
        return true;
    };
    AppearancePreferences prefs;
    if (!read(0, prefs.regular) || !read(4, prefs.code))
        return {};
    return prefs;
}

bool DraftStore::setAppearancePreferences(const AppearancePreferences &prefs)
{
    Statement row;
    const auto bind = [&](int index, const EditorAppearance &mode) {
        const auto family = mode.family.toUtf8();
        return sqlite3_bind_text(row.sql, index, family.constData(), family.size(), SQLITE_TRANSIENT) == SQLITE_OK
            && sqlite3_bind_int(row.sql, index + 1, mode.size) == SQLITE_OK
            && sqlite3_bind_int(row.sql, index + 2, mode.spacing) == SQLITE_OK
            && sqlite3_bind_int(row.sql, index + 3, mode.wrap) == SQLITE_OK;
    };
    return db_ && validAppearance(prefs.regular.family, prefs.regular.size, prefs.regular.spacing)
        && validAppearance(prefs.code.family, prefs.code.size, prefs.code.spacing)
        && sqlite3_exec(db_, "CREATE TABLE IF NOT EXISTS appearance (id INTEGER PRIMARY KEY CHECK(id=1),"
                             "family TEXT NOT NULL, size INTEGER NOT NULL, spacing INTEGER NOT NULL, wrap INTEGER NOT NULL,"
                             "code_family TEXT NOT NULL, code_size INTEGER NOT NULL, code_spacing INTEGER NOT NULL,"
                             "code_wrap INTEGER NOT NULL) STRICT", nullptr, nullptr, nullptr) == SQLITE_OK
        && row.prepare(db_, "INSERT OR REPLACE INTO appearance VALUES(1,?,?,?,?,?,?,?,?)")
        && bind(1, prefs.regular) && bind(5, prefs.code)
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
