#include "clockd/store.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <sys/stat.h>

namespace {

using HyprShelld::Clock::Store;

QVariantMap start(Store &store, const QVariant &duration = 10000, const QVariant &label = QStringLiteral("Tea"))
{
    return store.request({{"action", "start"}, {"durationMs", duration}, {"label", label}});
}

QVariantMap command(Store &store, const QString &name, const QString &id = {})
{
    return store.request({{"action", name}, {"id", id}});
}

QVariantMap timer(Store &store, int index = 0)
{
    return command(store, "read").value("timers").toList().value(index).toMap();
}

class ClockStoreTest final : public QObject {
    Q_OBJECT

    Store::Time time_;
    Store::Now now_ = [this] { return time_; };

    void elapse(qint64 ms)
    {
        time_.utcMs += ms;
        time_.bootMs += ms;
    }

private slots:
    void init()
    {
        time_ = {1800000000000, 100000, "boot-1"};
    }

    void simultaneousTimersPauseRestartAndRemove()
    {
        QTemporaryDir directory;
        Store store(directory.path(), now_);
        QVERIFY(!start(store, 6000, QStringLiteral(" 教室 ")).contains("error"));
        const auto first = timer(store).value("id").toString();
        QCOMPARE(timer(store).value("label").toString(), QStringLiteral("教室"));
        elapse(1255);
        QVERIFY(!start(store, 3000).contains("error"));
        const auto second = timer(store, 1).value("id").toString();
        QVERIFY(!first.isEmpty() && first != second);
        QVERIFY(!command(store, "pause", first).contains("error"));
        QVERIFY(command(store, "pause", first).contains("error"));
        QVERIFY(command(store, "dismiss", first).contains("error"));
        QVERIFY(command(store, "delivered", second).contains("error"));
        elapse(3000);
        QVERIFY(store.tick());
        QCOMPARE(timer(store).value("remainingMs").toLongLong(), 4745);
        QCOMPARE(timer(store, 1).value("status").toString(), "finished");
        QVERIFY(!command(store, "restart", second).contains("error"));
        const auto nextId = timer(store, 1).value("id").toString();
        QVERIFY(second != nextId);
        QCOMPARE(timer(store, 1).value("remainingMs").toLongLong(), 3000);
        QVERIFY(!timer(store, 1).value("pending").toBool());
        QVERIFY(command(store, "delivered", second).contains("error"));
        QVERIFY(!command(store, "remove", nextId).contains("error"));
        Store reopened(directory.path(), now_);
        QCOMPARE(timer(reopened).value("status").toString(), "paused");
        QVERIFY(timer(reopened, 1).isEmpty());
        QVERIFY(!command(reopened, "resume", first).contains("error"));
        elapse(4744);
        QVERIFY(!reopened.tick());
        QCOMPARE(timer(reopened).value("remainingMs").toLongLong(), 1);
        elapse(1);
        QVERIFY(reopened.tick());
        QVERIFY(!command(reopened, "dismiss", first).contains("error"));
        QVERIFY(timer(reopened).isEmpty());
    }

    void bootTimeAndRebootRecovery()
    {
        QTemporaryDir directory;
        {
            Store store(directory.path(), now_);
            QVERIFY(!start(store).contains("error"));
            elapse(1500);
            time_.utcMs += 7200000;
            QVERIFY(store.tick());
            QVERIFY(!store.tick());
            QCOMPARE(timer(store).value("remainingMs").toLongLong(), 8500);
        }
        elapse(1300);
        {
            Store restarted(directory.path(), now_);
            QCOMPARE(timer(restarted).value("remainingMs").toLongLong(), 7200);
            time_.utcMs -= 3600000;
            QVERIFY(restarted.tick());
            QCOMPARE(timer(restarted).value("remainingMs").toLongLong(), 7200);
        }
        time_.utcMs += 6000;
        time_.bootId = "boot-2";
        time_.bootMs = 100;
        Store rebooted(directory.path(), now_);
        QVERIFY(rebooted.tick());
        QCOMPARE(timer(rebooted).value("remainingMs").toLongLong(), 1200);
        time_.utcMs += 3600000;
        elapse(1200);
        QVERIFY(rebooted.tick());
        QCOMPARE(timer(rebooted).value("status").toString(), "finished");
    }

    void missedCompletionPersistsUntilDelivery()
    {
        QTemporaryDir directory;
        {
            Store store(directory.path(), now_);
            QVERIFY(!start(store).contains("error"));
            QVERIFY(!start(store).contains("error"));
        }
        time_.bootId.clear();
        time_.utcMs += 10001;
        {
            Store recovered(directory.path(), now_);
            QVERIFY(recovered.tick());
            QVERIFY(!recovered.tick());
            QVERIFY(timer(recovered).value("pending").toBool());
            QVERIFY(timer(recovered, 1).value("pending").toBool());
        }
        {
            Store pending(directory.path(), now_);
            QVERIFY(timer(pending).value("pending").toBool());
            QVERIFY(!command(pending, "delivered", timer(pending).value("id").toString()).contains("error"));
        }
        Store verified(directory.path(), now_);
        QVERIFY(!verified.tick());
        QCOMPARE(timer(verified).value("status").toString(), "finished");
        QVERIFY(!timer(verified).value("pending").toBool());
        QVERIFY(timer(verified, 1).value("pending").toBool());
    }

    void invalidInputAndCapacity()
    {
        QTemporaryDir directory;
        Store store(directory.path(), now_);
        for (const auto &duration : QVariantList{true, -1, 0, 999, 3000.5, "6000", 359999001})
            QVERIFY(start(store, duration).contains("error"));
        for (const auto &label : QVariantList{false, QString(81, 'a'), "Bad\nlabel"})
            QVERIFY(start(store, 5000, label).contains("error"));
        QVERIFY(command(store, "unknown").contains("error"));
        QVERIFY(timer(store).isEmpty());
        QVERIFY(!start(store, 359999000).contains("error"));
        for (int i = 1; i < 64; ++i)
            QVERIFY(!start(store, 1000).contains("error"));
        QVERIFY(start(store).contains("error"));
        Store recovered(directory.path(), now_);
        QCOMPARE(command(recovered, "read").value("timers").toList().size(), 64);
    }

    void optionalLabelSurvivesRestart()
    {
        QTemporaryDir directory;
        {
            Store store(directory.path(), now_);
            const auto response = store.request({{"action", "start"}, {"durationMs", 2000.0}});
            QVERIFY(!response.contains("error"));
        }
        Store restarted(directory.path(), now_);
        QVERIFY(!command(restarted, "read").contains("error"));
        QCOMPARE(timer(restarted).value("remainingMs").toLongLong(), 2000);
        QVERIFY(timer(restarted).value("label").toString().isEmpty());
    }

    void failedSaveRollsBackAndTickRetries()
    {
        QTemporaryDir directory;
        const QString path = directory.filePath("private/clock");
        Store store(path, now_);
        QVERIFY(!start(store).contains("error"));
        struct stat st{};
        QCOMPARE(::stat(QFile::encodeName(path).constData(), &st), 0);
        QCOMPARE(st.st_mode & 0777, 0700u);
        QCOMPARE(::stat(QFile::encodeName(path + "/timers.json").constData(), &st), 0);
        QCOMPARE(st.st_mode & 0777, 0600u);
        QCOMPARE(::chmod(QFile::encodeName(path).constData(), 0755), 0);
        QVERIFY(start(store).contains("error"));
        QVERIFY(timer(store, 1).isEmpty());
        elapse(10000);
        QVERIFY(!store.tick());
        QVERIFY(!timer(store).value("pending").toBool());
        QCOMPARE(::chmod(QFile::encodeName(path).constData(), 0700), 0);
        QVERIFY(store.tick());
        QVERIFY(!command(store, "read").contains("error"));
        QVERIFY(timer(store).value("pending").toBool());
    }

    void unsafeOrCorruptStateIsNotOverwritten()
    {
        QTemporaryDir directory;
        const QString path = directory.filePath("clock");
        const QString alias = directory.filePath("alias");
        Store initial(path, now_);
        QVERIFY(!start(initial).contains("error"));
        QVERIFY(QFile::link(path, alias));
        Store linked(alias, now_);
        QVERIFY(start(linked).contains("error"));

        QFile file(path + "/timers.json");
        QVERIFY(file.open(QFile::ReadOnly));
        auto data = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        auto rows = data.value("timers").toArray();
        rows.append(rows.at(0));
        data["timers"] = rows;
        const QList<QByteArray> corrupt{"", "{", QJsonDocument(data).toJson(), QByteArray(131073, ' ')};
        for (const auto &bytes : corrupt) {
            QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
            QCOMPARE(file.write(bytes), bytes.size());
            file.close();
            Store blocked(path, now_);
            QVERIFY(command(blocked, "read").contains("error"));
            QVERIFY(start(blocked).contains("error"));
            QVERIFY(file.open(QFile::ReadOnly));
            QCOMPARE(file.readAll(), bytes);
            file.close();
        }
    }

    void realClock()
    {
        const auto now = Store::systemTime();
        QVERIFY(now.utcMs > 0);
        QVERIFY(now.bootMs >= 0);
        QTemporaryDir directory;
        Store store(directory.path());
        QVERIFY(!start(store, 1000).contains("error"));
        QTRY_COMPARE_WITH_TIMEOUT((store.tick(), timer(store).value("status").toString()), "finished", 2500);
    }
};

} // namespace

QTEST_GUILESS_MAIN(ClockStoreTest)
#include "clock_store_test.moc"
