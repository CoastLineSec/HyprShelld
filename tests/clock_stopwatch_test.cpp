#include "clockd/stopwatch.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <sys/stat.h>

namespace {

using HyprShelld::Clock::Stopwatch;
using HyprShelld::Clock::Store;

QVariantMap command(Stopwatch &watch, const QString &name = "read")
{
    return watch.request({{"action", name}});
}

QVariantMap state(Stopwatch &watch)
{
    return command(watch).value("stopwatch").toMap();
}

class StopwatchTest final : public QObject {
    Q_OBJECT

    Store::Time time_;
    Store::Now now_ = [this] { return time_; };

    void elapse(qint64 delta)
    {
        time_.utcMs += delta;
        time_.bootMs += delta;
    }

private slots:
    void init() { time_ = {1800000000000, 100000, "boot-1"}; }

    void lapsAndPausesSurviveRestarts()
    {
        QTemporaryDir directory;
        {
            Stopwatch watch(directory.path(), now_);
            QCOMPARE(state(watch).value("status"), "idle");
            QVERIFY(!command(watch, "stopwatchStart").contains("error"));
            elapse(2200);
            QVERIFY(!command(watch, "stopwatchLap").contains("error"));
            elapse(1350);
            QVERIFY(!command(watch, "stopwatchLap").contains("error"));
            elapse(300);
        }
        Stopwatch reopened(directory.path(), now_);
        QCOMPARE(state(reopened).value("status"), "running");
        QCOMPARE(state(reopened).value("elapsedMs").toLongLong(), 3850);
        auto splits = state(reopened).value("laps").toList();
        QCOMPARE(splits.size(), 2);
        QCOMPARE(splits[0].toLongLong(), 2200);
        QCOMPARE(splits[1].toLongLong() - splits[0].toLongLong(), 1350);
        QVERIFY(!command(reopened, "stopwatchPause").contains("error"));
        elapse(3600000);
        Stopwatch paused(directory.path(), now_);
        QCOMPARE(state(paused).value("status"), "paused");
        QCOMPARE(state(paused).value("elapsedMs").toLongLong(), 3850);
        QVERIFY(!command(paused, "stopwatchResume").contains("error"));
        elapse(150);
        QVERIFY(!command(paused, "stopwatchPause").contains("error"));
        const auto ended = time_.utcMs;
        elapse(10000);
        QVERIFY(!command(paused, "stopwatchReset").contains("error"));
        Stopwatch reset(directory.path(), now_);
        QCOMPARE(state(reset).value("elapsedMs").toLongLong(), 0);
        QCOMPARE(state(reset).value("status"), "idle");
        QVERIFY(state(reset).value("laps").toList().isEmpty());
        const auto history = state(reset).value("history").toList();
        QCOMPARE(history.size(), 1);
        const auto entry = history.first().toMap();
        QCOMPARE(entry.value("endedAtMs").toLongLong(), ended);
        QCOMPARE(entry.value("elapsedMs").toLongLong(), 4000);
        QCOMPARE(entry.value("laps").toList(), splits);
    }

    void suspendClockChangeAndReboot()
    {
        QTemporaryDir directory;
        Stopwatch watch(directory.path(), now_);
        command(watch, "stopwatchStart");
        elapse(4000);
        time_.utcMs -= 3600000;
        QCOMPARE(state(watch).value("elapsedMs").toLongLong(), 4000);
        command(watch, "stopwatchLap");
        elapse(45000);
        time_.bootId = "boot-2";
        time_.bootMs = 30;
        Stopwatch recovered(directory.path(), now_);
        QCOMPARE(state(recovered).value("elapsedMs").toLongLong(), 49000);
        time_.utcMs += 7200000;
        elapse(12000);
        QCOMPARE(state(recovered).value("elapsedMs").toLongLong(), 61000);
        Stopwatch restarted(directory.path(), now_);
        QCOMPARE(state(restarted).value("elapsedMs").toLongLong(), 61000);
        command(restarted, "stopwatchPause");
        time_.bootId.clear();
        elapse(60000);
        Stopwatch paused(directory.path(), now_);
        QCOMPARE(state(paused).value("elapsedMs").toLongLong(), 61000);
    }

    void failedRebootCheckpointKeepsTimingUntilNextSave()
    {
        QTemporaryDir directory;
        Stopwatch initial(directory.path(), now_);
        QVERIFY(!command(initial, "stopwatchStart").contains("error"));
        elapse(3000);
        time_.bootId = "boot-2";
        time_.bootMs = 100;
        const auto path = QFile::encodeName(directory.path());
        int samples = 0;
        Stopwatch recovered(directory.path(), [&] {
            // Make the directory fail the private-state check after reading the previous run.
            if (++samples == 2)
                ::chmod(path.constData(), 0755);
            return time_;
        });
        QVERIFY(command(recovered).contains("error"));
        QVERIFY(!state(recovered).contains("error"));
        QCOMPARE(::chmod(path.constData(), 0700), 0);
        time_.utcMs += 3600000;
        elapse(1200);
        QVERIFY(!command(recovered, "stopwatchPause").contains("error"));
        Stopwatch reopened(directory.path(), now_);
        QCOMPARE(state(reopened).value("elapsedMs").toLongLong(), 4200);
        QCOMPARE(state(reopened).value("status"), "paused");
    }

    void invalidTransitionsAndLapLimit()
    {
        QTemporaryDir directory;
        Stopwatch watch(directory.path(), now_);
        for (const auto *name : {"stopwatchLap", "stopwatchPause", "stopwatchResume", "stopwatchReset", "other"})
            QVERIFY(command(watch, name).contains("error"));
        command(watch, "stopwatchStart");
        for (const auto *name : {"stopwatchLap", "stopwatchStart", "stopwatchResume", "stopwatchReset"})
            QVERIFY(command(watch, name).contains("error"));
        const int limit = state(watch).value("lapLimit").toInt();
        QCOMPARE(limit, 200);
        for (int i = 0; i < limit; ++i) {
            elapse(123);
            QVERIFY(!command(watch, "stopwatchLap").contains("error"));
        }
        elapse(10);
        QVERIFY(command(watch, "stopwatchLap").contains("error"));
        QVERIFY(!command(watch, "stopwatchPause").contains("error"));
        QVERIFY(command(watch, "stopwatchLap").contains("error"));
        Stopwatch recovered(directory.path(), now_);
        QCOMPARE(state(recovered).value("laps").toList().size(), limit);
    }

    void boundedHistoryAndClear()
    {
        QTemporaryDir directory;
        Stopwatch watch(directory.path(), now_);
        for (int i = 1; i <= 25; ++i) {
            command(watch, "stopwatchStart");
            elapse(i * 500);
            command(watch, "stopwatchPause");
            QVERIFY(!command(watch, "stopwatchReset").contains("error"));
        }
        Stopwatch recovered(directory.path(), now_);
        const auto history = state(recovered).value("history").toList();
        QCOMPARE(history.size(), 20);
        QCOMPARE(history.first().toMap().value("elapsedMs").toLongLong(), 12500);
        QCOMPARE(history.last().toMap().value("elapsedMs").toLongLong(), 3000);
        command(recovered, "stopwatchStart");
        elapse(100);
        command(recovered, "stopwatchLap");
        elapse(200);
        QVERIFY(!command(recovered, "stopwatchClear").contains("error"));
        elapse(400);
        Stopwatch cleared(directory.path(), now_);
        QCOMPARE(state(cleared).value("elapsedMs").toLongLong(), 700);
        QCOMPARE(state(cleared).value("laps").toList().size(), 1);
        QVERIFY(state(cleared).value("history").toList().isEmpty());
    }

    void privateStorageRollbackAndCorruption()
    {
        QTemporaryDir directory;
        const QString path = directory.filePath("clock");
        Stopwatch watch(path, now_);
        QVERIFY(!command(watch, "stopwatchStart").contains("error"));
        elapse(1000);
        QVERIFY(!command(watch, "stopwatchLap").contains("error"));
        struct stat st{};
        QCOMPARE(::stat(QFile::encodeName(path).constData(), &st), 0);
        QCOMPARE(st.st_mode & 0777, 0700u);
        QFile file(path + "/stopwatch.json");
        QCOMPARE(::stat(QFile::encodeName(file.fileName()).constData(), &st), 0);
        QCOMPARE(st.st_mode & 0777, 0600u);
        QCOMPARE(::chmod(QFile::encodeName(path).constData(), 0755), 0);
        QVERIFY(command(watch, "stopwatchPause").contains("error"));
        QCOMPARE(state(watch).value("status"), "running");
        QCOMPARE(::chmod(QFile::encodeName(path).constData(), 0700), 0);
        QVERIFY(file.open(QFile::ReadOnly));
        auto data = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        data["laps"] = QJsonArray{500, 300};
        for (const auto &bad : {QByteArray("{"), QJsonDocument(data).toJson(), QByteArray(131073, ' ')}) {
            QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
            QCOMPARE(file.write(bad), bad.size());
            file.close();
            Stopwatch blocked(path, now_);
            QVERIFY(command(blocked).contains("error"));
            QVERIFY(command(blocked, "stopwatchStart").contains("error"));
            QVERIFY(file.open(QFile::ReadOnly));
            QCOMPARE(file.readAll(), bad);
            file.close();
        }
    }
};

} // namespace

QTEST_GUILESS_MAIN(StopwatchTest)
#include "clock_stopwatch_test.moc"
