#include "network/metrics/network_usage_store.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QFile>
#include <QTimeZone>
#include <sqlite3.h>

using namespace HyprShelld;

class NetworkMetricsTest : public QObject {
    Q_OBJECT
private slots:
    void demandAndProjection()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        NetworkSampleSource source(nullptr, daemon.fullServerName());
        NetworkCountersByName rows;
        connect(&source, &NetworkSampleSource::sample, this,
            [&](qint64, int, const NetworkCountersByName &sample) { rows = sample; });
        QVERIFY(!daemon.hasPendingConnections());
        source.setDemand(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"network\",\"subscribe\"]}}\n");
        QTRY_VERIFY(peer->canReadLine());
        QStringList methods;
        while (peer->canReadLine()) {
            const auto message = QJsonDocument::fromJson(peer->readLine()).object();
            methods << message["method"].toString();
            if (methods.last() == u"setModules")
                QCOMPARE(message["params"].toObject()["modules"].toVariant().toStringList(),
                    QStringList { QStringLiteral("network") });
        }
        QCOMPARE(methods, QStringList({ "setModules", "acquire", "subscribe" }));
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        peer->write("{\"id\":3,\"result\":{\"seq\":1,\"tsMs\":" + QByteArray::number(now)
            + ",\"intervalMs\":3000,\"cpu\":{\"unrelated\":7},\"network\":{\"interfaces\":["
              "{\"name\":\"eth0\",\"rx\":25,\"tx\":20,\"rxRate\":8.5,\"txRate\":3},"
              "{\"name\":\"bad/name\",\"rx\":0,\"tx\":0,\"rxRate\":0,\"txRate\":0}]}}}\n");
        QTRY_COMPARE(rows.size(), 1);
        QCOMPARE(rows.first().received, 25);
        QCOMPARE(rows.first().receiveRate, 8.5);
        QVERIFY(source.available());
        source.setDemand(false);
        QTRY_COMPARE(peer->state(), QLocalSocket::UnconnectedState);
        QVERIFY(!source.available());
    }

    void coverageAndReset()
    {
        QTemporaryDir dir;
        const auto start = QDateTime(QDateTime::currentDateTimeUtc().date(), QTime(1, 0), QTimeZone::UTC)
                               .toMSecsSinceEpoch();
        NetworkUsageStore recorder(dir.path());
        auto tick = [&](int seconds, int rx, int tx, int index) {
            recorder.observe(start + 1000LL * seconds, 1000, { { "eth0", { rx, tx, 0, 0, index } } });
        };
        tick(0, 100, 100, 4);
        tick(1, 250, 180, 4);
        tick(2, 5, 7, 4); // Counter reset
        tick(3, 15, 57, 4);
        tick(4, 1000, 1000, 6); // Recreated interface
        tick(60, 9000, 9000, 6); // Suspend
        recorder.interrupt();
        tick(61, 10000, 10000, 6);
        tick(62, 11000, 10200, 6);
        QVERIFY2(recorder.flush(), qPrintable(recorder.error()));
        NetworkUsageStore reader(dir.path());
        auto rows = reader.history("eth0", 7);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toMap()["received"].toLongLong(), 1160);
        QCOMPARE(rows.first().toMap()["sent"].toLongLong(), 330);
        QCOMPARE(rows.first().toMap()["coverageMs"].toLongLong(), 3000);
        QCOMPARE(rows.first().toMap()["firstMs"].toLongLong(), start);
        QCOMPARE(rows.first().toMap()["lastMs"].toLongLong(), start + 62000);
        QVERIFY(reader.history("unmeasured", 30).isEmpty());
        QCOMPARE(reader.interfaces(), QStringList { "eth0" });
        tick(63, 22000, 12000, 6);
        QVERIFY(reader.clear());
        QVERIFY(recorder.flush());
        QVERIFY(reader.history("eth0", 30).isEmpty());
        tick(64, 23000, 13000, 6);
        tick(65, 23200, 13300, 6);
        QVERIFY(recorder.flush());
        rows = reader.history("eth0", 1);
        QCOMPARE(rows.first().toMap()["received"].toLongLong(), 200);
        QCOMPARE(rows.first().toMap()["sent"].toLongLong(), 300);
    }

    void restartingRecorderExcludesUnobservedTraffic()
    {
        QTemporaryDir dir;
        const auto start = QDateTime(QDateTime::currentDateTimeUtc().date(), QTime(1, 0), QTimeZone::UTC).toMSecsSinceEpoch();
        {
            NetworkUsageStore first(dir.path());
            first.observe(start, 1000, {{"eth0", {5, 10, 0, 0, 3}}});
            first.observe(start + 1000, 1000, {{"eth0", {105, 210, 0, 0, 3}}});
            QVERIFY(first.flush());
        }
        NetworkUsageStore next(dir.path());
        next.observe(start + 90000, 1000, {{"eth0", {20000, 30000, 0, 0, 3}}});
        next.observe(start + 91000, 1000, {{"eth0", {20070, 30050, 0, 0, 3}}});
        QVERIFY(next.flush());
        auto day = next.history("eth0", 30).first().toMap();
        QCOMPARE(day.value("received").toLongLong(), 170);
        QCOMPARE(day.value("sent").toLongLong(), 250);
        QCOMPARE(day.value("coverageMs").toLongLong(), 2000);
    }

    void prunesExpiredTotalsWhileRecordingIsOff()
    {
        QTemporaryDir dir;
        NetworkUsageStore store(dir.path());
        QVERIFY(store.clear());
        sqlite3 *db = nullptr;
        QCOMPARE(sqlite3_open(QFile::encodeName(dir.filePath("usage.sqlite3")).constData(), &db), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "INSERT INTO days VALUES(date('now','-30 days'),'expired',1,2,3,4,5);"
                                 "INSERT INTO days VALUES(date('now','-29 days'),'keep',1,2,3,4,5);",
                              nullptr, nullptr, nullptr), SQLITE_OK);
        QVERIFY2(store.prune(), qPrintable(store.error()));
        sqlite3_stmt *stmt = nullptr;
        QCOMPARE(sqlite3_prepare_v2(db, "SELECT name FROM days", -1, &stmt, nullptr), SQLITE_OK);
        QCOMPARE(sqlite3_step(stmt), SQLITE_ROW);
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0))), QByteArray("keep"));
        QCOMPARE(sqlite3_step(stmt), SQLITE_DONE);
        sqlite3_finalize(stmt);
        sqlite3_close(db);
    }

    void readingDuringFirstSchemaTransaction()
    {
        QTemporaryDir dir;
        sqlite3 *db = nullptr;
        QCOMPARE(sqlite3_open(QFile::encodeName(dir.filePath("usage.sqlite3")).constData(), &db), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "BEGIN IMMEDIATE; CREATE TABLE uncommitted(value INTEGER)", nullptr, nullptr, nullptr), SQLITE_OK);
        NetworkUsageStore reader(dir.path());
        QVERIFY(reader.interfaces().isEmpty());
        QVERIFY(reader.error().isEmpty());
        QVERIFY(reader.history("eth0", 7).isEmpty());
        QVERIFY(reader.error().isEmpty());
        QCOMPARE(sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
        sqlite3_close(db);
        QVERIFY(reader.clear());
        QVERIFY(reader.history("eth0", 7).isEmpty());
        QVERIFY(reader.error().isEmpty());
    }

    void recordingReportsUnwritableStorage()
    {
        QTemporaryDir dir;
        const auto file = dir.filePath("file");
        QFile blocker(file);
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        NetworkUsageStore store(file + "/unavailable");
        QVERIFY(!store.observe(1000, 1000, {}));
        QVERIFY(!store.error().isEmpty());
    }

    void missingHistoryDoesNotCreateStorage()
    {
        QTemporaryDir dir;
        const QString missing = dir.filePath("missing");
        NetworkUsageStore reader(missing);
        QVERIFY(reader.history("eth0", 7).isEmpty());
        QVERIFY(reader.interfaces().isEmpty());
        QVERIFY(reader.prune());
        QVERIFY(!QFileInfo::exists(missing));
    }
};

QTEST_GUILESS_MAIN(NetworkMetricsTest)
#include "network_metrics_test.moc"
