#include "weather_network.h"
#include "weatherd/outlook.h"
#include "weatherd/places.h"
#include "weatherd/protocol.h"

#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

namespace {

using namespace HyprShelld::Weather;
using WeatherTest::Network;
constexpr qint64 start = 1800000000;
constexpr int quarter = 900;

QByteArray air(bool pollen = false, qint64 timestamp = start)
{
    QVariantMap units{{"time", "unixtime"}, {"us_aqi", "USAQI"}, {"european_aqi", "EAQI"},
                      {"pm2_5", "μg/m³"}, {"pm10", "μg/m³"}, {"ozone", "μg/m³"},
                      {"grass_pollen", "grains/m³"}, {"birch_pollen", "grains/m³"}};
    QVariantMap data{{"time", QVariantList{timestamp, timestamp + 3600}},
                     {"us_aqi", QVariantList{36, 41}}, {"european_aqi", QVariantList{22, 23}},
                     {"pm2_5", QVariantList{6.1, 8.4}}, {"pm10", QVariantList{7.6, QVariant{}}},
                     {"ozone", QVariantList{-1, "bad value"}},
                     {"grass_pollen", QVariantList{QVariant{}, QVariant{}}}};
    if (pollen) data["birch_pollen"] = QVariantList{0, 7};
    return encode({{"hourly", data}, {"hourly_units", units}});
}

QByteArray rain(qint64 timestamp = start, QVariantList totals = {0, 0.1, 0.3, 0})
{
    // At timestamp the amount describes an already finished quarter-hour.
    QVariantList times{timestamp}, amounts{3.5};
    for (const auto &mm : totals) {
        timestamp += quarter;
        times.append(timestamp);
        amounts.append(mm);
    }
    return encode({{"minutely_15_units", QVariantMap{{"time", "unixtime"}, {"precipitation", "mm"}}},
                   {"minutely_15", QVariantMap{{"time", times}, {"precipitation", amounts}}}});
}

class WeatherOutlookTest final : public QObject {
    Q_OBJECT
    qint64 now_ = start;
    Outlook::Clock clock_ = [this] { return now_; };
    QList<Notice> notices_;
    bool success_ = true;
    Notifier notify_ = [this](QObject *, const Notice &notice, Receipt done) {
        notices_.append(notice);
        done(success_);
    };
    QVariantMap place_;
    QString id_;

private slots:
    void init()
    {
        now_ = start;
        success_ = true;
        notices_.clear();
        place_ = coordinates(28.54, -81.38);
        id_ = place_.value("id").toString();
    }

    void locationAndSourceConsent()
    {
        QTemporaryDir directory;
        Network network;
        Outlook outlook(directory.path(), network, notify_, clock_);
        auto distant = coordinates(-33.86, 151.21);
        const auto id = distant.value("id").toString();
        distant["notify"] = true;
        QVERIFY(Outlook::supportsRain(place_));
        QVERIFY(Outlook::supportsRain(coordinates(52.52, 13.41)));
        QVERIFY(!Outlook::supportsRain(distant));
        QVERIFY(!Outlook::supportsRain({}));
        outlook.setWatches({QVariantMap{}}, true);
        outlook.setWatches({distant}, false);
        QVERIFY(network.requests.isEmpty());
        outlook.setWatches({distant, distant}, true);
        QCOMPARE(network.requests.size(), 1);
        const auto req = network.requests.first()->request();
        QCOMPARE(req.url().scheme(), "https");
        QCOMPARE(req.url().host(), "air-quality-api.open-meteo.com");
        QCOMPARE(QUrlQuery(req.url()).queryItemValue("latitude"), "-33.8600");
        QVERIFY(!req.url().toString().contains(id));
        QCOMPARE(req.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
                 int(QNetworkRequest::ManualRedirectPolicy));
        QCOMPARE(req.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt(),
                 int(QNetworkRequest::Manual));
        QCOMPARE(req.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt(),
                 int(QNetworkRequest::Manual));
        network.requests.last()->complete(air());
        now_ += 3500;
        outlook.tick();
        QCOMPARE(network.requests.size(), 1);
        const auto snapshot = outlook.snapshot(id);
        QCOMPARE(snapshot.value("notify"), false);
        QCOMPARE(snapshot.value("rain").toMap().value("supported"), false);
        QVERIFY(notices_.isEmpty());
        const auto current = snapshot.value("air").toMap().value("current").toMap();
        QCOMPARE(current.value("us"), 36.);
        QCOMPARE(current.value("eu"), 22.);
        QCOMPARE(current.value("pm25"), 6.1);
        QVERIFY(!current.contains("o3"));
        QVERIFY(!current.contains("pollen"));
    }

    void airPollenAndIntervalAlignment()
    {
        QTemporaryDir directory;
        Network network;
        Outlook outlook(directory.path(), network, notify_, clock_);
        const auto berlin = coordinates(52.52, 13.41);
        const auto id = berlin.value("id").toString();
        outlook.setWatches({berlin}, true);
        network.requests.first()->complete(air(true));
        const auto before = outlook.snapshot(id).value("air").toMap();
        QCOMPARE(before.value("stale"), false);
        QCOMPARE(before.value("current").toMap().value("pollen").toMap().value("birch"), 0.);
        QCOMPARE(before.value("hourly").toList().size(), 2);
        now_ += 2;
        outlook.tick();
        QCOMPARE(network.requests.size(), 2);
        const auto url = network.requests.last()->url();
        QCOMPARE(url.host(), "api.open-meteo.com");
        QCOMPARE(QUrlQuery(url).queryItemValue("minutely_15"), "precipitation");
        network.requests.last()->complete(rain());
        const auto periods = outlook.snapshot(id).value("rain").toMap().value("periods").toList();
        QCOMPARE(periods.size(), 4);
        QCOMPARE(periods.first().toMap().value("time"), start);
        QCOMPARE(periods.first().toMap().value("end"), start + quarter);
        QCOMPARE(periods.first().toMap().value("mm"), 0.);
        QCOMPARE(periods.at(1).toMap().value("mm"), 0.1);
        QVERIFY(notices_.isEmpty());
        now_ += 3600;
        const auto later = outlook.snapshot(id);
        const auto current = later.value("air").toMap().value("current").toMap();
        QCOMPARE(current.value("pollen").toMap().value("birch"), 7.);
        QVERIFY(!current.contains("pm10"));
        QVERIFY(later.value("rain").toMap().value("periods").toList().isEmpty());
    }

    void consentDeduplicationAndRecovery()
    {
        QTemporaryDir directory;
        Network network;
        place_["notify"] = true;
        {
            Outlook outlook(directory.path(), network, notify_, clock_);
            outlook.setWatches({place_}, true);
            network.requests.first()->complete(air());
            now_ += 2;
            outlook.tick();
            QCOMPARE(network.requests.size(), 2);
            network.requests.last()->complete(rain());
            QCOMPARE(notices_.size(), 1);
            QVERIFY(!notices_.first().urgent);
            QVERIFY(!notices_.first().body.contains("-81."));
            QVERIFY(!notices_.first().title.contains("28."));
            for (int i = 0; i < 10; ++i) outlook.tick();
            QCOMPARE(network.requests.size(), 2);
            const auto file = QFileInfo(directory.filePath("outlook.json"));
            QVERIFY(file.exists());
            QVERIFY(!file.permissions().testAnyFlags(QFile::ReadGroup | QFile::ReadOther));
        }
        Outlook outlook(directory.path(), network, notify_, clock_);
        outlook.setWatches({place_}, true);
        QCOMPARE(network.requests.size(), 2);
        QCOMPARE(outlook.snapshot(id_).value("rain").toMap().value("stale"), false);
        now_ += quarter;
        outlook.tick();
        QCOMPARE(network.requests.size(), 3);
        network.requests.last()->complete(rain(start + quarter));
        QCOMPARE(notices_.size(), 1);
        now_ += 2 * 3600;
        outlook.tick();
        QCOMPARE(network.requests.size(), 4);
        auto *old = network.requests.last();
        outlook.setWatches({}, true);
        QVERIFY(old->cancelled);
        old->complete(rain(start + quarter + 2 * 3600));
        QCOMPARE(notices_.size(), 1);
        QCOMPARE(outlook.snapshot(id_).value("enabled"), false);
        QVERIFY(!QFileInfo::exists(directory.filePath("outlook.json")));
    }

    void requiresDryThenWet_data()
    {
        QTest::addColumn<QVariantList>("totals");
        QTest::addColumn<int>("notifications");
        QTest::newRow("already-wet") << QVariantList{0.3, 0, 0.1, 0.3} << 0;
        QTest::newRow("gap") << QVariantList{0, QVariant{}, 0.1, 0.3} << 0;
        QTest::newRow("trace") << QVariantList{0, 0.01, 0, 0} << 0;
        QTest::newRow("later") << QVariantList{0, 0, 0, 0, 2} << 0;
        QTest::newRow("soon") << QVariantList{0, 0, 0.2, 0} << 1;
    }

    void clearingCacheIgnoresLateReceipts()
    {
        QTemporaryDir directory;
        const auto cache = directory.filePath("outlook.json");
        Network network;
        place_["notify"] = true;
        Receipt acknowledge;
        Outlook outlook(directory.path(), network, [&](QObject *, const Notice &, Receipt done) {
            acknowledge = std::move(done);
        }, clock_);
        outlook.setWatches({place_}, true);
        network.requests.last()->complete(air());
        now_ += 2;
        outlook.tick();
        QCOMPARE(network.requests.size(), 2);
        network.requests.last()->complete(rain());
        QVERIFY(acknowledge);
        QVERIFY(QFileInfo::exists(cache));
        QVERIFY(outlook.clearCache());
        acknowledge(true);
        QVERIFY(!QFileInfo::exists(cache));
        QVERIFY(outlook.snapshot(id_).value("air").toMap().value("current").toMap().isEmpty());
        QVERIFY(outlook.snapshot(id_).value("rain").toMap().value("periods").toList().isEmpty());
        now_ += 2;
        outlook.setWatches({place_}, true);
        QCOMPARE(network.requests.size(), 3);
        auto *reply = network.requests.last();
        QVERIFY(outlook.clearCache());
        QVERIFY(reply->cancelled);
        reply->complete(air());
        QVERIFY(!QFileInfo::exists(cache));
    }

    void requiresDryThenWet()
    {
        QFETCH(QVariantList, totals);
        QFETCH(int, notifications);
        QTemporaryDir directory;
        Network network;
        Outlook outlook(directory.path(), network, notify_, clock_);
        place_["notify"] = true;
        outlook.setWatches({place_}, true);
        network.requests.last()->complete("not-json");
        now_ += 2;
        outlook.tick();
        QCOMPARE(network.requests.size(), 2);
        network.requests.last()->complete(rain(start, totals));
        QCOMPARE(notices_.size(), notifications);
        QVERIFY(!outlook.snapshot(id_).value("air").toMap().value("error").toString().isEmpty());
        QCOMPARE(outlook.snapshot(id_).value("rain").toMap().value("stale"), false);
    }

    void failureBackoffAndStaleData()
    {
        QTemporaryDir directory;
        Network network;
        Outlook outlook(directory.path(), network, notify_, clock_);
        place_["notify"] = true;
        success_ = false;
        outlook.setWatches({place_}, true);
        network.requests.last()->complete(air());
        now_ += 2;
        outlook.tick();
        QCOMPARE(network.requests.size(), 2);
        network.requests.last()->complete(rain());
        QCOMPARE(notices_.size(), 1);
        QVERIFY(!outlook.snapshot(id_).value("notificationError").toString().isEmpty());
        now_ += quarter;
        outlook.tick();
        QCOMPARE(network.requests.size(), 3);
        network.requests.last()->complete("{}", 429, "600");
        const auto stale = outlook.snapshot(id_).value("rain").toMap();
        QCOMPARE(stale.value("stale"), true);
        QCOMPARE(stale.value("periods").toList().size(), 3);
        now_ += 599;
        outlook.tick();
        QCOMPARE(network.requests.size(), 3);
        ++now_;
        success_ = true;
        outlook.tick();
        QCOMPARE(network.requests.size(), 4);
        network.requests.last()->complete(rain(start + quarter));
        QCOMPARE(notices_.size(), 2);
        QVERIFY(outlook.snapshot(id_).value("notificationError").toString().isEmpty());
        QCOMPARE(outlook.snapshot(id_).value("rain").toMap().value("stale"), false);
    }
};

} // namespace

QTEST_GUILESS_MAIN(WeatherOutlookTest)
#include "weather_outlook_test.moc"
