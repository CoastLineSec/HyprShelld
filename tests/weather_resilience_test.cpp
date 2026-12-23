#include "weather_network.h"
#include "weatherd/feed.h"
#include "weatherd/places.h"
#include "weatherd/protocol.h"
#include "weatherd/storage.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

namespace {
using namespace HyprShelld::Weather;
using HyprShelld::SyncConditions;
using WeatherTest::Network;

constexpr qint64 start = 1800000000;
constexpr int hour = 3600;
const SyncConditions online{.online = true, .meteringKnown = true};

QVariantMap preferences()
{
    return {{"place", coordinates(28.54, -81.38)}, {"provider", "openmeteo"}, {"units", "metric"}};
}

QByteArray sample(qint64 from = start)
{
    QVariantList times, temperatures;
    for (int i = 0; i < 72; ++i) {
        times.append(from + i * hour);
        temperatures.append(7 + i % 24);
    }
    const QVariantMap hourly{{"time", times}, {"temperature_2m", temperatures}};
    return encode({{"hourly", hourly}});
}

QVariantMap state(const Feed &feed)
{
    return feed.snapshot().value("state").toMap();
}

class WeatherResilienceTest final : public QObject {
    Q_OBJECT
    qint64 now_ = start;
    Feed::Clock clock_ = [this] { return now_; };
private slots:
    void init() { now_ = start; }

    void rapidAuthorityChangesAndLateReplies()
    {
        QTemporaryDir directory;
        Network network;
        Feed feed(directory.filePath("forecast.json"), network, clock_, nullptr);
        auto denied = preferences();
        denied["authorized"] = false;
        feed.apply(preferences(), online, false);
        QCOMPARE(network.requests.size(), 1);
        auto *old = network.requests.first();
        for (int i = 0; i < 100; ++i) {
            feed.apply(denied, online, false);
            feed.tick();
            QVERIFY(state(feed).isEmpty());
            feed.apply(preferences(), online, true);
            feed.update(true);
        }
        QCOMPARE(network.requests.size(), 1);
        QVERIFY(old->cancelled);
        QVERIFY(!state(feed).contains("authorized"));
        now_ += 15;
        feed.tick();
        QCOMPARE(network.requests.size(), 2);
        old->complete(sample(start - hour));
        QVERIFY(feed.snapshot().value("busy").toBool());
        QVERIFY(!state(feed).contains("current"));
        network.requests.last()->complete(sample());
        QCOMPARE(state(feed).value("current").toMap().value("temp"), 7.);
        QSignalSpy changes(&feed, &Feed::changed);
        for (int i = 0; i < 1000; ++i) {
            feed.tick();
            QVERIFY(!state(feed).value("stale").toBool());
        }
        QCOMPARE(changes.size(), 0);
        QCOMPARE(network.requests.size(), 2);
    }

    void manualRefreshHonorsConnectivityAndSourceCadence()
    {
        QTemporaryDir directory;
        Network network;
        Feed feed(directory.filePath("forecast.json"), network, clock_, nullptr);
        feed.apply(preferences(), {.online = false, .meteringKnown = true}, true);
        feed.update(true);
        QVERIFY(network.requests.isEmpty());
        feed.apply(preferences(), online, false);
        QCOMPARE(network.requests.size(), 1);
        network.requests.first()->complete(sample());
        now_ += 1500;
        feed.update(true);
        QCOMPARE(network.requests.size(), 1);
        now_ += hour;
        feed.update(true);
        QCOMPARE(network.requests.size(), 2);
    }

    void clearingForecastStillHonorsRefreshInterval()
    {
        QTemporaryDir directory;
        Network network;
        Feed feed(directory.filePath("forecast.json"),network,clock_,nullptr);
        feed.apply(preferences(),online,true);
        network.requests.first()->complete(sample());
        QVERIFY(state(feed).contains("current"));
        feed.clearCache();
        QVERIFY(!state(feed).contains("current"));
        feed.update(true);
        feed.tick();
        QCOMPARE(network.requests.size(),1);
        now_ += 2*hour;
        feed.tick();
        QCOMPARE(network.requests.size(),2);
    }

    void retryAfterSurvivesProcessRestart_data()
    {
        QTest::addColumn<QByteArray>("retry");
        QTest::newRow("seconds") << QByteArray("3600");
        const auto until = QDateTime::fromSecsSinceEpoch(start + hour, QTimeZone::UTC);
        QTest::newRow("http-date") << QLocale::c().toString(until, "ddd, dd MMM yyyy HH:mm:ss 'GMT'").toLatin1();
    }

    void retryAfterSurvivesProcessRestart()
    {
        QFETCH(QByteArray, retry);
        QTemporaryDir directory;
        const auto path = directory.filePath("forecast.json");
        Network network;
        {
            Feed feed(path, network, clock_, nullptr);
            feed.apply(preferences(), online, true);
            network.requests.first()->complete("private error text", 429, retry);
        }
        const auto cache = readFile(path, 1024);
        QCOMPARE(cache.value("retry").toLongLong(), start + hour);
        QVERIFY(!cache.contains("body"));
        QVERIFY(!encode(cache).contains("private error text"));
        now_ += hour - 1;
        for (int i = 0; i < 20; ++i) {
            Feed restarted(path, network, clock_, nullptr);
            restarted.apply(preferences(), online, true);
            restarted.update(true);
            restarted.tick();
            QVERIFY(!state(restarted).contains("current"));
        }
        QCOMPARE(network.requests.size(), 1);
        ++now_;
        Feed recovered(path, network, clock_, nullptr);
        recovered.apply(preferences(), online, false);
        QCOMPARE(network.requests.size(), 2);
        network.requests.last()->complete(sample());
        QCOMPARE(state(recovered).value("current").toMap().value("temp"), 8.);
        QCOMPARE(readFile(path, 65536).value("retry").toLongLong(), 0);
    }

    void wakeRollsForwardEvenWhenOffline()
    {
        QTemporaryDir directory;
        Network network;
        Feed feed(directory.filePath("forecast.json"), network, clock_, nullptr);
        feed.apply(preferences(), online, false);
        network.requests.first()->complete(sample());
        const auto current = state(feed).value("current").toMap();
        QCOMPARE(current.value("temp"), 7.);
        QVERIFY(!current.value("timeLabel").toString().isEmpty());
        feed.apply(preferences(), {.sleeping = true}, false);
        now_ += 25 * hour;
        feed.apply(preferences(), {.online = false, .meteringKnown = true}, false);
        const auto resumed = state(feed);
        QCOMPARE(resumed.value("current").toMap().value("temp"), 8.);
        QCOMPARE(resumed.value("current").toMap().value("time"), now_);
        QCOMPARE(resumed.value("hourly").toList().size(), 47);
        QCOMPARE(resumed.value("daily").toList().first().toMap().value("date"),
                 resumed.value("current").toMap().value("date"));
        QVERIFY(resumed.value("daily").toList().first().toMap().contains("moonPhase"));
        QVERIFY(resumed.value("stale").toBool());
        QCOMPARE(network.requests.size(), 1);
        now_ += 90 * hour;
        feed.tick();
        QVERIFY(state(feed).value("expired").toBool());
        QCOMPARE(state(feed).value("current").toMap().value("time"), start);
    }

    void failedUpdatePreservesUsableCacheDuringBackoff()
    {
        QTemporaryDir directory;
        Network network;
        const auto path = directory.filePath("forecast.json");
        {
            Feed feed(path, network, clock_, nullptr);
            feed.apply(preferences(), online, false);
            network.requests.first()->complete(sample());
            now_ += hour * 2;
            feed.tick();
            QCOMPARE(network.requests.size(), 2);
            network.requests.last()->complete("{");
        }
        Feed restored(path, network, clock_, nullptr);
        restored.apply(preferences(), online, true);
        const auto snapshot = state(restored);
        QVERIFY(snapshot.value("stale").toBool());
        QCOMPARE(snapshot.value("current").toMap().value("temp"), 9.);
        QCOMPARE(snapshot.value("updated"), start);
        QCOMPARE(network.requests.size(), 2);
        now_ += 120;
        restored.tick();
        QCOMPARE(network.requests.size(), 3);
    }
};
} // namespace

QTEST_GUILESS_MAIN(WeatherResilienceTest)
#include "weather_resilience_test.moc"
