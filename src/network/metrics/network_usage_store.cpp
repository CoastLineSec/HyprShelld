#include "network_usage_store.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimeZone>
#include <sqlite3.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
using Db = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
using Stmt = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

Stmt prepare(sqlite3 *db, const char *sql)
{
    sqlite3_stmt *stmt = nullptr;
    sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr);
    return { stmt, sqlite3_finalize };
}

Db openStore(const QString &directory, bool write, QString &error)
{
    error.clear();
    const QString path = directory + QStringLiteral("/usage.sqlite3");
    if (!write && !QFileInfo::exists(path))
        return { nullptr, sqlite3_close };
    if (write && !QDir().mkpath(directory)) {
        error = QObject::tr("Cannot create the network usage directory.");
        return { nullptr, sqlite3_close };
    }
    const QFileInfo info(directory);
    if (info.ownerId() != getuid() || info.isSymLink() || !info.isDir()
        || (write && ::chmod(QFile::encodeName(directory).constData(), 0700) != 0)) {
        error = QObject::tr("The network usage directory is unavailable.");
        return { nullptr, sqlite3_close };
    }
    sqlite3 *raw = nullptr;
    const int result = sqlite3_open_v2(QFile::encodeName(path).constData(), &raw,
        (write ? SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE : SQLITE_OPEN_READONLY) | SQLITE_OPEN_NOFOLLOW,
        nullptr);
    Db db(raw, sqlite3_close);
    if (result != SQLITE_OK) {
        error = QObject::tr("Cannot open network usage history.");
        return { nullptr, sqlite3_close };
    }
    sqlite3_busy_timeout(raw, 1000);
    if (write
        && sqlite3_exec(raw,
               "PRAGMA secure_delete=ON; BEGIN IMMEDIATE; CREATE TABLE IF NOT EXISTS days(day TEXT,name TEXT,rx INTEGER,tx INTEGER,ms "
               "INTEGER,firstMs INTEGER,lastMs INTEGER,PRIMARY KEY(day,name));"
               "CREATE TABLE IF NOT EXISTS state(id INTEGER PRIMARY KEY CHECK(id=1),generation INTEGER NOT "
               "NULL);"
               "INSERT OR IGNORE INTO state VALUES(1,0); COMMIT;",
               nullptr, nullptr, nullptr)
            != SQLITE_OK) {
        error = QObject::tr("Cannot initialize network usage history.");
        return { nullptr, sqlite3_close };
    }
    if (!write) {
        // SQLite publishes the filename before its first schema transaction commits.
        // Readers can legitimately see an empty schema during this interval.
        auto tables = prepare(raw, "SELECT 1 FROM sqlite_schema WHERE type='table' LIMIT 1");
        const int step = tables ? sqlite3_step(tables.get()) : SQLITE_ERROR;
        if (step != SQLITE_ROW) {
            if (step != SQLITE_DONE)
                error = QObject::tr("Cannot read network usage history.");
            return { nullptr, sqlite3_close };
        }
    }
    return db;
}
qint64 generation(sqlite3 *db)
{
    auto q = prepare(db, "SELECT generation FROM state WHERE id=1");
    return q && sqlite3_step(q.get()) == SQLITE_ROW ? sqlite3_column_int64(q.get(), 0) : -1;
}
int bindText(sqlite3_stmt *stmt, int slot, const QString &s)
{
    const auto utf8 = s.toUtf8();
    return sqlite3_bind_text(stmt, slot, utf8.constData(), utf8.size(), SQLITE_TRANSIENT);
}
QString columnText(sqlite3_stmt *stmt, int slot)
{
    return QString::fromUtf8(reinterpret_cast<const char *>(sqlite3_column_text(stmt, slot)));
}
QDate utcDate(qint64 epoch) { return QDateTime::fromMSecsSinceEpoch(epoch, QTimeZone::UTC).date(); }
}

NetworkUsageStore::NetworkUsageStore(QString directory)
    : directory_(directory.isEmpty()
              ? QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)
                  + QStringLiteral("/hyprshelld/network-usage")
              : std::move(directory))
{
}

void NetworkUsageStore::interrupt()
{
    previous_.clear();
    timestamp_ = 0;
}

bool NetworkUsageStore::observe(qint64 when, int interval, const NetworkCountersByName &current)
{
    if (generation_ < 0) {
        auto db = openStore(directory_, true, error_);
        if (!db || (generation_ = generation(db.get())) < 0) {
            if (error_.isEmpty()) error_ = QObject::tr("Cannot read the network usage history revision.");
            interrupt();
            return false;
        }
    }
    const auto day = utcDate(when);
    const auto elapsed = when - timestamp_;
    // Never assign an unobserved overnight, suspend, reset or reconnection gap to today.
    if (timestamp_ && elapsed > 0 && elapsed <= 2LL * interval + 3000 && utcDate(timestamp_) == day) {
        for (auto it = current.cbegin(); it != current.cend(); ++it) {
            const auto old = previous_.constFind(it.key());
            if (old == previous_.cend() || old->ifindex != it->ifindex || old->received > it->received
                || old->sent > it->sent)
                continue;
            auto &totals = pending_[{ day.toString(Qt::ISODate), it.key() }];
            totals.rx += it->received - old->received;
            totals.tx += it->sent - old->sent;
            totals.ms += elapsed;
            if (!totals.start)
                totals.start = timestamp_;
            totals.end = when;
        }
    }
    previous_ = current;
    timestamp_ = when;
    return true;
}

bool NetworkUsageStore::flush()
{
    if (pending_.isEmpty())
        return true;
    auto db = openStore(directory_, true, error_);
    if (!db)
        return false;
    auto exec = [&](const char *sql) {
        return sqlite3_exec(db.get(), sql, nullptr, nullptr, nullptr) == SQLITE_OK;
    };
    if (!exec("BEGIN IMMEDIATE")) {
        error_ = QObject::tr("Network usage history is busy.");
        return false;
    }
    const qint64 actual = generation(db.get());
    if (actual < 0) {
        error_ = QObject::tr("Cannot check the history revision.");
        return false;
    }
    if (actual != generation_) { // Settings cleared the history while this writer had a buffered interval.
        generation_ = actual;
        pending_.clear();
        interrupt();
        return exec("COMMIT");
    }
    auto insert = prepare(db.get(),
        "INSERT INTO days VALUES(?,?,?,?,?,?,?) ON CONFLICT(day,name) DO UPDATE SET "
        "rx=rx+excluded.rx,tx=tx+excluded.tx,ms=ms+excluded.ms,firstMs=min(firstMs,excluded.firstMs),"
        "lastMs=max(lastMs,excluded.lastMs)");
    if (!insert) {
        error_ = QObject::tr("Cannot prepare network usage history.");
        return false;
    }
    for (auto it = pending_.cbegin(); it != pending_.cend(); ++it) {
        auto q = insert.get();
        sqlite3_reset(q);
        bindText(q, 1, it.key().first);
        bindText(q, 2, it.key().second);
        sqlite3_bind_int64(q, 3, it->rx);
        sqlite3_bind_int64(q, 4, it->tx);
        sqlite3_bind_int64(q, 5, it->ms);
        sqlite3_bind_int64(q, 6, it->start);
        sqlite3_bind_int64(q, 7, it->end);
        if (sqlite3_step(q) != SQLITE_DONE) {
            error_ = QObject::tr("Cannot save network usage.");
            return false;
        }
    }
    // A cap on adapter churn also bounds the database when interface names are continuously recycled.
    if (!exec("DELETE FROM days WHERE day < date('now','-29 days') OR day > date('now');"
              "DELETE FROM days WHERE rowid IN (SELECT rowid FROM days ORDER BY day DESC,rowid DESC LIMIT "
              "-1 OFFSET 7680);"
              "COMMIT")) {
        error_ = QObject::tr("Cannot save network usage history.");
        return false;
    }
    pending_.clear();
    return true;
}

bool NetworkUsageStore::prune()
{
    if (!QFileInfo::exists(directory_ + QStringLiteral("/usage.sqlite3")))
        return true;
    auto db = openStore(directory_, true, error_);
    if (!db)
        return false;
    if (sqlite3_exec(db.get(), "DELETE FROM days WHERE day < date('now','-29 days') OR day > date('now')",
            nullptr, nullptr, nullptr)
        != SQLITE_OK) {
        error_ = QObject::tr("Cannot expire old network usage history.");
        return false;
    }
    return true;
}

bool NetworkUsageStore::clear()
{
    auto db = openStore(directory_, true, error_);
    if (!db)
        return false;
    if (sqlite3_exec(db.get(),
            "PRAGMA secure_delete=ON; BEGIN IMMEDIATE; DELETE FROM days;"
            "UPDATE state SET generation=generation+1 WHERE id=1; COMMIT;",
            nullptr, nullptr, nullptr)
        != SQLITE_OK) {
        error_ = QObject::tr("Cannot clear network usage history.");
        return false;
    }
    pending_.clear();
    generation_ = -1;
    interrupt();
    return true;
}

QVariantList NetworkUsageStore::history(const QString &name, int days) const
{
    QVariantList result;
    auto db = openStore(directory_, false, error_);
    if (!db || name.isEmpty())
        return result;
    auto q = prepare(db.get(),
        "SELECT day,rx,tx,ms,firstMs,lastMs FROM days WHERE name=? AND day>=? AND day<=date('now') ORDER "
        "BY day");
    if (!q) {
        error_ = QObject::tr("Cannot read network usage history.");
        return result;
    }
    bindText(q.get(), 1, name);
    bindText(q.get(), 2,
        QDateTime::currentDateTimeUtc().date().addDays(1 - qBound(1, days, 30)).toString(Qt::ISODate));
    while (sqlite3_step(q.get()) == SQLITE_ROW)
        result.append(QVariantMap { { "day", columnText(q.get(), 0) },
            { "received", sqlite3_column_int64(q.get(), 1) }, { "sent", sqlite3_column_int64(q.get(), 2) },
            { "coverageMs", sqlite3_column_int64(q.get(), 3) },
            { "firstMs", sqlite3_column_int64(q.get(), 4) },
            { "lastMs", sqlite3_column_int64(q.get(), 5) } });
    return result;
}

QStringList NetworkUsageStore::interfaces() const
{
    QStringList result;
    auto db = openStore(directory_, false, error_);
    if (!db)
        return result;
    auto q = prepare(db.get(),
        "SELECT DISTINCT name FROM days WHERE day BETWEEN date('now','-29 days') AND date('now') ORDER BY "
        "name LIMIT 256");
    if (!q) {
        error_ = QObject::tr("Cannot read network usage history.");
        return result;
    }
    while (sqlite3_step(q.get()) == SQLITE_ROW)
        result.append(columnText(q.get(), 0));
    return result;
}
}
