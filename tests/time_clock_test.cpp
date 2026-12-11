#include "time_clock.h"
#include "time/wall_clock_timer.h"

#include <QCoreApplication>
#include <QFile>
#include <QSignalSpy>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QtTest>

#include <cstdio>
#include <sys/timerfd.h>

using HyprShelld::TimeClock;

class TimeClockTest final : public QObject {
    Q_OBJECT
    static void verifyCadence(QSocketNotifier *notifier, bool seconds)
    {
        QVERIFY(notifier);
        const auto before = QDateTime::currentMSecsSinceEpoch();
        itimerspec timer{};
        QCOMPARE(timerfd_gettime(static_cast<int>(notifier->socket()), &timer), 0);
        const auto after = QDateTime::currentMSecsSinceEpoch();
        const auto remaining = timer.it_value.tv_sec * 1000
            + timer.it_value.tv_nsec / 1000000;
        const auto firstExpected = TimeClock::millisecondsToBoundary(before, seconds);
        const auto lastExpected = TimeClock::millisecondsToBoundary(after, seconds);
        // Crossing the boundary during the observation can leave an unread,
        // expired timer; it is not a different requested cadence.
        if (lastExpected <= firstExpected) {
            QVERIFY2(remaining <= firstExpected + 5, "timer exceeds requested boundary");
            QVERIFY2(remaining >= lastExpected - 5, "timer uses a faster cadence than demand");
        }
        QCOMPARE(timer.it_interval.tv_sec, 0);
        QCOMPARE(timer.it_interval.tv_nsec, 0);
    }

private slots:
    void exactBoundaries_data()
    {
        QTest::addColumn<qint64>("now");
        QTest::addColumn<bool>("seconds");
        QTest::addColumn<int>("delay");
        QTest::newRow("minute") << qint64(0) << false << 60000;
        QTest::newRow("before-minute") << qint64(59999) << false << 1;
        QTest::newRow("second") << qint64(1000) << true << 1000;
        QTest::newRow("late-callback") << qint64(6250) << true << 750;
        QTest::newRow("forward-step") << qint64(190123) << false << 49877;
        QTest::newRow("backward-step") << qint64(-1234) << false << 1234;
        QTest::newRow("before-epoch-second") << qint64(-1) << true << 1;
    }

    void exactBoundaries()
    {
        QFETCH(qint64, now);
        QFETCH(bool, seconds);
        QFETCH(int, delay);
        QCOMPARE(TimeClock::millisecondsToBoundary(now, seconds), delay);
    }

    void oneTimerAndExactSharedWallTime()
    {
        const auto baseline = qApp->findChildren<QSocketNotifier *>().size();
        TimeClock first;
        TimeClock second;
        QVERIFY(!first.running());
        QVERIFY(first.now().isValid());
        QCOMPARE(qApp->findChildren<QSocketNotifier *>().size(), baseline);
        first.setRunning(true);
        QCOMPARE(qApp->findChildren<QSocketNotifier *>().size(), baseline + 1);
        auto *notifier = qApp->findChildren<QSocketNotifier *>().back();
        verifyCadence(notifier, false);
        second.setSeconds(true);
        second.setRunning(true);
        QCOMPARE(qApp->findChildren<QSocketNotifier *>().size(), baseline + 1);
        verifyCadence(notifier, true);
        QCOMPARE(first.now(), second.now());
        QSignalSpy ticks(&second, &TimeClock::nowChanged);
        QVERIFY(ticks.wait(1500));
        QCOMPARE(first.now(), second.now());
        QVERIFY(qAbs(first.now().toMSecsSinceEpoch() - QDateTime::currentMSecsSinceEpoch()) < 500);
        second.setRunning(false);
        QCOMPARE(qApp->findChildren<QSocketNotifier *>().size(), baseline + 1);
        verifyCadence(notifier, false);
        first.setRunning(false);
        QCOMPARE(qApp->findChildren<QSocketNotifier *>().size(), baseline);
    }

    void stoppedConsumersKeepSnapshotAndReleaseDemand()
    {
        const auto baseline = qApp->findChildren<QSocketNotifier *>().size();
        TimeClock stopped;
        QSignalSpy ticks(&stopped, &TimeClock::nowChanged);
        const auto snapshot = stopped.now();
        {
            TimeClock active;
            active.setSeconds(true);
            active.setRunning(true);
            QSignalSpy activeTicks(&active, &TimeClock::nowChanged);
            QVERIFY(activeTicks.wait(1500));
            QCOMPARE(stopped.now(), snapshot);
            QCOMPARE(ticks.size(), 0);
        }
        QCOMPARE(qApp->findChildren<QSocketNotifier *>().size(), baseline);
        stopped.setRunning(true);
        QVERIFY(stopped.now() > snapshot);
        stopped.setRunning(false);
        QCOMPARE(qApp->findChildren<QSocketNotifier *>().size(), baseline);
    }

    void explicitRefreshReadsWallTimeWithoutEnablingTicker()
    {
        const auto baseline = qApp->findChildren<QSocketNotifier *>().size();
        TimeClock clock;
        QTest::qWait(2);
        clock.refresh();
        QVERIFY(qAbs(clock.now().toMSecsSinceEpoch() - QDateTime::currentMSecsSinceEpoch()) < 100);
        QVERIFY(!clock.running());
        QCOMPARE(qApp->findChildren<QSocketNotifier *>().size(), baseline);
    }

    void enablingSecondsUpdatesAllVisibleClocksImmediately()
    {
        TimeClock bar;
        TimeClock settings;
        bar.setRunning(true);
        settings.setRunning(true);
        const auto before = bar.now();
        QTest::qSleep(12);
        settings.setSeconds(true);
        QVERIFY(settings.now() > before);
        QCOMPARE(settings.now(), bar.now());
    }

    void missedTicksResumeAtWallTimeWithoutReplaying()
    {
        TimeClock clock;
        clock.setSeconds(true);
        clock.setRunning(true);
        QSignalSpy ticks(&clock, &TimeClock::nowChanged);
        // Stop event delivery across at least two boundaries.
        QTest::qSleep(2050);
        QCOMPARE(ticks.count(), 0);
        QCoreApplication::processEvents();
        QCOMPARE(ticks.count(), 1);
        QVERIFY(qAbs(clock.now().toMSecsSinceEpoch() - QDateTime::currentMSecsSinceEpoch()) < 500);
        clock.setRunning(false);
    }

    void localZoneReplacementWakesOnlyActiveTimers()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("localtime");
        const auto replaceZone = [&](const QString &id) {
            const auto link = dir.filePath("replacement");
            QVERIFY(QFile::link("/usr/share/zoneinfo/" + id, link));
            QCOMPARE(std::rename(QFile::encodeName(link), QFile::encodeName(path)), 0);
        };
        replaceZone("Etc/UTC");
        HyprShelld::WallClockTimer timer(nullptr, path);
        QSignalSpy wake(&timer, &HyprShelld::WallClockTimer::timeout);
        connect(&timer, &HyprShelld::WallClockTimer::timeout, &timer, [&] { timer.start(60000); });
        timer.start(60000);
        QFile unrelated(dir.filePath("unrelated"));
        QVERIFY(unrelated.open(QIODevice::WriteOnly));
        unrelated.close();
        QTest::qWait(50);
        QCOMPARE(wake.size(), 0);
        replaceZone("Asia/Kathmandu");
        QTRY_COMPARE(wake.size(), 1);
        replaceZone("Australia/Lord_Howe");
        QTRY_COMPARE(wake.size(), 2);
        timer.stop();
        replaceZone("Etc/UTC");
        QTest::qWait(50);
        QCOMPARE(wake.size(), 2);
        QVERIFY(timer.findChildren<QSocketNotifier *>().isEmpty());
    }

    void rearmingAndStoppingDiscardOldDeadlines()
    {
        HyprShelld::WallClockTimer timer;
        QSignalSpy wake(&timer, &HyprShelld::WallClockTimer::timeout);
        timer.start(5);
        timer.start(60000);
        QTest::qWait(40);
        QCOMPARE(wake.size(), 0);
        timer.startAt(QDateTime::currentMSecsSinceEpoch() - 1000);
        QTRY_COMPARE(wake.size(), 1);
        QVERIFY(timer.findChildren<QSocketNotifier *>().isEmpty());
        timer.start(5);
        timer.stop();
        QTest::qWait(40);
        QCOMPARE(wake.size(), 1);
    }
};

QTEST_GUILESS_MAIN(TimeClockTest)
#include "time_clock_test.moc"
