#include "weather_network.h"
#include "weatherd/explore.h"
#include "weatherd/places.h"
#include "weatherd/protocol.h"

#include <QTest>
#include <QTimeZone>
#include <QUrlQuery>

using namespace HyprShelld::Weather;
using namespace WeatherTest;

class ExploreTest final : public QObject
{
    Q_OBJECT
    const QVariantMap cape = coordinates(28.4, -80.55);
  private slots:
    void explicitOnly()
    {
        Network network;
        Explore data(network);
        data.load("storms");
        data.select(cape, true);
        data.load("history");
        data.select(cape, false);
        data.load("https://example.org/");
        QVERIFY(network.requests.isEmpty());
        data.load("marine");
        data.load("marine");
        QCOMPARE(network.requests.size(), 1);
        auto *reply = network.requests.first();
        QCOMPARE(reply->url().host(), "marine-api.open-meteo.com");
        data.select(coordinates(42.4, -80.5), false);
        QVERIFY(reply->cancelled);
        reply->complete("{}");
        QVERIFY(data.snapshot().isEmpty());
    }

    void selectStationAndDatum()
    {
        Network network;
        Explore data(network);
        data.select(cape, false);
        data.load("tides");
        auto *directory = network.requests.first();
        QVERIFY(!directory->url().toString().contains("28.4"));
        directory->complete(
            R"({"stations":[{"name":"Far","lat":29.4,"lng":-80.55,"id":"1111111"},
            {"name":"Jetty","lat":28.41,"lng":-80.55,"id":"8721604"}]})");
        QCOMPARE(network.requests.size(), 2);
        auto *request = network.requests.last();
        QUrlQuery query(request->url());
        QCOMPARE(query.queryItemValue("station"), "8721604");
        QCOMPARE(query.queryItemValue("datum"), "MLLW");
        const auto soon = QDateTime::currentDateTimeUtc().addSecs(3600);
        const QVariantList events{
            QVariantMap{{"t", soon.toString("yyyy-MM-dd HH:mm")}, {"v", "-0.2"}, {"type", "L"}}};
        request->complete(encode({{"predictions", events}}));
        auto card = data.snapshot().value("tides").toMap();
        QCOMPARE(card.value("station"), "Jetty");
        QCOMPARE(card.value("items").toList().size(), 1);
        const auto low = card.value("items").toList().first().toMap();
        QCOMPARE(low.value("height").toDouble(), -0.2);
        QCOMPARE(low.value("time").toLongLong(), soon.toSecsSinceEpoch() / 60 * 60);
    }

    void datedObservations()
    {
        Network network;
        Explore data(network);
        data.select(cape, false);
        data.load("marine");
        const auto now = QDateTime::currentSecsSinceEpoch();
        QVariantMap hours{{"time", QVariantList{now - 100}}, {"wave_height", QVariantList{1.5}}};
        network.requests.last()->complete(
            encode({{"latitude", 28.4}, {"longitude", -80.55}, {"hourly", hours}}));
        const auto card = data.snapshot().value("marine").toMap();
        QCOMPARE(card.value("waveHeight").toDouble(), 1.5);
        QVERIFY(!card.contains("seaTemperature"));
        data.load("history");
        auto *request = network.requests.last();
        const auto end = QUrlQuery(request->url()).queryItemValue("end_date");
        const auto day = QDate::fromString(end, Qt::ISODate);
        const QVariantMap days{{"time", QVariantList{end, day.addDays(-1).toString(Qt::ISODate)}},
                               {"temperature_2m_max", QVariantList{23, 26}}};
        request->complete(encode({{"daily", days}}));
        const auto years = data.snapshot().value("history").toMap().value("items").toList();
        if (QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone("America/New_York")).date().day() !=
            day.day())
            return;
        QCOMPARE(years.size(), 1);
        QCOMPARE(years.first().toMap().value("high"), 23);
    }

    void stormRevisions()
    {
        Network network;
        Explore data(network);
        data.select(cape, false);
        data.load("storms");
        const auto stamp = QDateTime::currentDateTimeUtc();
        QVariantMap row{
            {"name", "Example"},     {"id", "al01"},
            {"intensity", "40"},     {"lastUpdate", stamp.toString(Qt::ISODate)},
            {"latitudeNumeric", 24}, {"publicAdvisory", QVariantMap{{"url", "https://example.org/fake"}}}};
        QVariantList samples{row};
        row["lastUpdate"] = stamp.addSecs(-7200).toString(Qt::ISODate);
        row["intensity"] = 70;
        samples.append(row);
        network.requests.last()->complete(encode({{"activeStorms", samples}}));
        const auto items = data.snapshot().value("storms").toMap().value("items").toList();
        QCOMPARE(items.size(), 1);
        auto latest = items.first().toMap();
        QCOMPARE(latest.value("wind").toDouble(), 40 * 1.852);
        QVERIFY(!latest.contains("url"));
    }

    void livePublicCoast()
    {
        if (!qEnvironmentVariableIsSet("HYPRSHELLD_WEATHER_LIVE_COAST"))
            QSKIP("Opt in to public NOAA and noncommercial Open-Meteo sample "
                  "requests.");
        QNetworkAccessManager network;
        Explore data(network);
        data.select(cape, false);
        for (const auto &kind : {"marine", "tides", "history", "storms"}) {
            data.load(kind);
            QTRY_VERIFY_WITH_TIMEOUT(!data.snapshot().value(kind).toMap().value("busy").toBool(), 55000);
            auto result = data.snapshot().value(kind).toMap();
            qInfo() << kind << result.keys() << result.value("items").toList().size();
            QVERIFY2(result.contains("updated"), qPrintable(result.value("error").toString()));
        }
    }
};

QTEST_GUILESS_MAIN(ExploreTest)
#include "weather_explore_test.moc"
