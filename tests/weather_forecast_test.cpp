#include "weatherd/forecast.h"
#include "weatherd/astronomy.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>
#include <QUrlQuery>

#include <limits>

namespace {

using namespace HyprShelld::Weather;

const QDateTime start(QDate(2026, 12, 23), QTime(3, 0), QTimeZone::utc());
const QTimeZone orlando("America/New_York");

QVariantMap parseOpen(QJsonObject hourly, QJsonObject current = {})
{
    const QJsonObject data{{"hourly", hourly}, {"current", current}};
    return parseForecast("openmeteo", QJsonDocument(data).toJson(), orlando, start.addSecs(2100));
}

QByteArray openDay(const QDate &date, const QTimeZone &zone)
{
    QJsonArray times;
    QJsonArray temperatures;
    QJsonArray amounts;
    const auto midnight = date.startOfDay(zone);
    const auto after = date.addDays(1).startOfDay(zone);
    for (auto at = midnight; at <= after; at = at.addSecs(3600)) {
        times.append(at.toSecsSinceEpoch());
        temperatures.append(at == after ? 45 : at.time().hour());
        amounts.append(at == midnight ? 25 : 1);
    }
    const QJsonObject hourly{{"time", times}, {"temperature_2m", temperatures},
                             {"precipitation", amounts}};
    return QJsonDocument(QJsonObject{{"hourly", hourly}}).toJson();
}

class WeatherForecastTest final : public QObject {
    Q_OBJECT
private slots:
    void seasonalSky()
    {
        const QTimeZone arctic("Europe/Oslo");
        QVERIFY(skyForDay({2026,6,21},arctic,69.65,18.96).value("polarDay").toBool());
        QVERIFY(skyForDay({2026,12,21},arctic,69.65,18.96).value("polarNight").toBool());
        const auto eclipse = skyForDay({2024,4,8},orlando,28.54,-81.38);
        QVERIFY(eclipse.value("illumination").toInt() < 3);
        QVERIFY(eclipse.value("sunrise").toInt() > 390);
        QVERIFY(eclipse.value("sunrise").toInt() < 450);
        QVERIFY(qAbs(eclipse.value("moonrise").toInt()-eclipse.value("sunrise").toInt()) < 50);
        QVERIFY(eclipse.value("moonset").toInt() > 1100);
    }

    void providerQueries()
    {
        const auto met = forecastUrl("met", 28.538335, -81.379237);
        QCOMPARE(met.scheme(), "https");
        QCOMPARE(met.host(), "api.met.no");
        QCOMPARE(met.path(), "/weatherapi/locationforecast/2.0/complete");
        QCOMPARE(QUrlQuery(met).queryItemValue("lat"), "28.5383");
        QCOMPARE(QUrlQuery(met).queryItemValue("lon"), "-81.3792");
        const auto open = forecastUrl("openmeteo", 0, 0);
        QCOMPARE(open.scheme(), "https");
        QCOMPARE(open.host(), "api.open-meteo.com");
        const QUrlQuery query(open);
        QCOMPARE(query.queryItemValue("timeformat"), "unixtime");
        QVERIFY(query.queryItemValue("hourly").split(',').contains("wind_gusts_10m"));
        QVERIFY(!query.hasQueryItem("apikey"));
        QVERIFY(forecastUrl("unknown", 1, 2).isEmpty());
        QVERIFY(forecastUrl("met", 91, 0).isEmpty());
        QVERIFY(forecastUrl("openmeteo", 0, -181).isEmpty());
        QVERIFY(forecastUrl("met", 10, std::numeric_limits<double>::quiet_NaN()).isEmpty());
    }

    void metPeriodsAndSourceTime()
    {
        const auto data = R"({"properties":{"meta":{"updated_at":"2026-12-23T01:15:08Z"},
          "timeseries":[
           {"time":"2026-12-23T03:00:00Z","data":{
             "instant":{"details":{"air_temperature":19.2,"apparent_air_temperature":18.8,
             "relative_humidity":92.9,"wind_speed":3.7,"wind_speed_of_gust":5,
             "ultraviolet_index_clear_sky":0,"wind_from_direction":127.3}},
             "next_1_hours":{"summary":{"symbol_code":"lightrainshowers_night"},
               "details":{"precipitation_amount":0.1}},
             "next_6_hours":{"summary":{"symbol_code":"fair_day"},
               "details":{"precipitation_amount":4,"probability_of_precipitation":80}}}},
           {"time":"2026-12-23T04:00:00Z","data":{
             "instant":{"details":{"air_temperature":17.4}},
             "next_6_hours":{"summary":{"symbol_code":"heavysnow"},
               "details":{"precipitation_amount":2.5,"probability_of_precipitation":50,
                          "air_temperature_max":25}}}},
           {"time":"2026-12-23T10:00:00Z","data":{
             "instant":{"details":{"air_temperature":21}},
             "next_6_hours":{"summary":{"symbol_code":"rainandthunder"},
               "details":{"air_temperature_min":16,"air_temperature_max":24}}}}
          ]}})";
        const auto result = parseForecast("met", data, orlando, start.addSecs(2455));
        QCOMPARE(result.value("issued").toLongLong(), start.toSecsSinceEpoch() - 6292);
        const auto current = result.value("current").toMap();
        QCOMPARE(current.value("time"), start.toSecsSinceEpoch());
        QCOMPARE(current.value("isDay"), false);
        QCOMPARE(current.value("temp"), 19.2);
        QCOMPARE(current.value("feels"), 18.8);
        QCOMPARE(current.value("icon"), "rain");
        QCOMPARE(current.value("humidity"), 92.9);
        QCOMPARE(current.value("direction"), 127.3);
        QCOMPARE(current.value("wind").toDouble(), 13.32);
        QCOMPARE(current.value("gust"), 18.);
        QCOMPARE(current.value("precip"), 0.1);
        QCOMPARE(current.value("interval"), 1);
        QVERIFY(!current.contains("probability"));
        QVERIFY(!current.contains("uv"));
        QCOMPARE(current.value("uvClearSky"), 0.);
        const auto rows = result.value("hourly").toList();
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows.at(1).toMap().value("icon"), "snow");
        QCOMPARE(rows.at(1).toMap().value("interval"), 6);
        QCOMPARE(rows.at(1).toMap().value("probability"), 50.);
        QVERIFY(!rows.at(1).toMap().contains("isDay"));
        QCOMPARE(rows.last().toMap().value("icon"), "storm");
        const auto days = result.value("daily").toList();
        QCOMPARE(days.size(), 2);
        QCOMPARE(days.first().toMap().value("date"), "2026-12-22");
        QCOMPARE(days.first().toMap().value("partial"), true);
        QVERIFY(!days.first().toMap().contains("precip"));
        QCOMPARE(days.first().toMap().value("high"), 19.2);
        QCOMPARE(days.last().toMap().value("low"), 16.);
        QCOMPARE(days.last().toMap().value("high"), 24.);
        const auto later = parseForecast("met", data, orlando, start.addSecs(4 * 3600));
        QCOMPARE(later.value("current").toMap().value("precip"), 2.5);
        QCOMPARE(later.value("hourly").toList().size(), 2);
        QVERIFY(parseForecast("met", data, orlando, start.addDays(1)).isEmpty());
    }

    void forecastAndInstantAreDifferentPeriods()
    {
        const auto epoch = start.toSecsSinceEpoch();
        const auto result = parseOpen({
            {"time", QJsonArray{epoch, epoch + 3600, epoch + 7200}},
            {"temperature_2m", QJsonArray{3, 2, 0}},
            {"weather_code", QJsonArray{71, 66, 96}},
            {"wind_speed_10m", QJsonArray{34}},
            {"wind_gusts_10m", QJsonArray{37, 45, 54}},
            {"visibility", QJsonArray{1500}},
            {"precipitation_probability", QJsonArray{0, 77, 80}},
            {"precipitation", QJsonArray{0, 1.5, 2.5}},
            {"snowfall", QJsonArray{0, 1, 0}}},
            {{"time", epoch + 900}, {"temperature_2m", 2.5}, {"is_day", 0}});
        const auto current = result.value("current").toMap();
        QCOMPARE(current.value("time"), epoch + 900);
        QCOMPARE(current.value("periodStart"), epoch);
        QCOMPARE(current.value("temp"), 2.5);
        QCOMPARE(current.value("icon"), "snow");
        QCOMPARE(current.value("isDay"), false);
        QCOMPARE(current.value("visibility"), 1.5);
        QCOMPARE(current.value("wind"), 34.);
        QCOMPARE(current.value("gust"), 45.);
        QCOMPARE(current.value("probability"), 77.);
        QCOMPARE(current.value("precip"), 1.5);
        QCOMPARE(current.value("snow"), 1.);
        const auto rows = result.value("hourly").toList();
        QCOMPARE(rows.first().toMap().value("temp"), 3.);
        QCOMPARE(rows.at(1).toMap().value("icon"), "sleet");
        QCOMPARE(rows.last().toMap().value("icon"), "storm");
        QVERIFY(!rows.last().toMap().contains("precip"));
    }

    void missingOrInvalidIsNotZero()
    {
        const auto epoch = start.toSecsSinceEpoch();
        const auto result = parseOpen({
            {"time", QJsonArray{epoch, epoch + 7200}},
            {"temperature_2m", QJsonArray{0, -1}},
            {"relative_humidity_2m", QJsonArray{101, 100}},
            {"wind_direction_10m", QJsonArray{-1}},
            {"wind_speed_10m", QJsonArray{"0"}},
            {"visibility", QJsonArray{QJsonValue::Null}},
            {"weather_code", QJsonArray{999, 0}},
            {"precipitation", QJsonArray{0, 2}}},
            {{"time", epoch + 3600}, {"temperature_2m", 24}});
        const auto current = result.value("current").toMap();
        QCOMPARE(current.value("temp"), 0.);
        for (const auto *key : {"humidity", "direction", "wind", "visibility", "precip", "icon"})
            QVERIFY(!current.contains(key));
        const auto later = result.value("hourly").toList().last().toMap();
        QCOMPARE(later.value("humidity"), 100.);
        QCOMPARE(later.value("icon"), "clear");
    }

    void localDayLength_data()
    {
        QTest::addColumn<QDate>("date");
        QTest::addColumn<int>("length");
        QTest::newRow("spring") << QDate(2026, 3, 8) << 23;
        QTest::newRow("ordinary") << QDate(2026, 4, 10) << 24;
        QTest::newRow("fall") << QDate(2026, 11, 1) << 25;
    }

    void localDayLength()
    {
        QFETCH(QDate, date);
        QFETCH(int, length);
        const auto data = openDay(date, orlando);
        const auto result = parseForecast("openmeteo", data, orlando, date.startOfDay(orlando));
        const auto days = result.value("daily").toList();
        QCOMPARE(days.size(), 2);
        const auto first = days.first().toMap();
        QCOMPARE(first.value("partial"), false);
        QCOMPARE(first.value("low"), 0.);
        QCOMPARE(first.value("high"), 23.);
        QCOMPARE(first.value("precip").toDouble(), double(length));
        QCOMPARE(result.value("hourly").toList().size(), length + 1);
        const auto later = parseForecast("openmeteo", data, orlando, date.addDays(1).startOfDay(orlando));
        QCOMPARE(later.value("yesterday").toMap(), first);
    }

    void rejectInvalidSeries()
    {
        const auto epoch = start.toSecsSinceEpoch();
        QVERIFY(parseForecast("met", "{", orlando, start).isEmpty());
        QVERIFY(parseForecast("unknown", "{}", orlando, start).isEmpty());
        QVERIFY(parseForecast("openmeteo", QByteArray(2200000, ' '), orlando, start).isEmpty());
        QVERIFY(parseOpen({{"time", QJsonArray{epoch}}, {"temperature_2m", QJsonArray{false}}}).isEmpty());
        QVERIFY(parseOpen({{"time", QJsonArray{epoch, epoch}}, {"temperature_2m", QJsonArray{1, 2}}}).isEmpty());
        QVERIFY(parseOpen({{"time", QJsonArray{epoch + 3600}}, {"temperature_2m", QJsonArray{0}}}).isEmpty());
        QVERIFY(parseOpen({{"time", QJsonArray{epoch * 1000}}, {"temperature_2m", QJsonArray{15}}}).isEmpty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(WeatherForecastTest)
#include "weather_forecast_test.moc"
