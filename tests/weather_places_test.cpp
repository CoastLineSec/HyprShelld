#include "weatherd/places.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QTest>

#include <limits>

namespace {

using namespace HyprShelld::Weather;

QVariantMap roundTrip(const QVariantMap &place)
{
    const auto bytes = QJsonDocument::fromVariant(place).toJson(QJsonDocument::Compact);
    return canonicalPlace(QJsonDocument::fromJson(bytes).toVariant().toMap());
}

class WeatherPlacesTest final : public QObject {
    Q_OBJECT
private slots:
    void coordinatesAndZoneFallback()
    {
        const auto place = coordinates(37.77491, -122.419412);
        QCOMPARE(place.value("lat").toDouble(), 37.7749);
        QCOMPARE(place.value("lon").toDouble(), -122.4194);
        QCOMPARE(place.value("zone"), "America/Los_Angeles");
        QCOMPARE(roundTrip(place), place);
        QCOMPARE(coordinates(0, 0).value("zone"), "UTC");
        QCOMPARE(roundTrip(coordinates(0, 0)), coordinates(0, 0));
        QCOMPARE(coordinates(-90, -180).value("zone"), "UTC");
        QVERIFY(coordinates(90.00001, 0).isEmpty());
        QVERIFY(coordinates(0, 180.00001).isEmpty());
        QVERIFY(coordinates(std::numeric_limits<double>::quiet_NaN(), 10).isEmpty());
        QVERIFY(coordinates(5, std::numeric_limits<double>::infinity()).isEmpty());
    }

    void canonicalIdentity()
    {
        auto place = coordinates(1, 0);
        place["zone"] = "Europe/London";
        place["label"] = "<img src='unsafe'/>";
        QCOMPARE(canonicalPlace(place), coordinates(1, 0));
        place["lon"] = "0";
        QVERIFY(canonicalPlace(place).isEmpty());
        place["lon"] = false;
        QVERIFY(canonicalPlace(place).isEmpty());
        place["lon"] = 1;
        QVERIFY(canonicalPlace(place).isEmpty());
        place.remove("lon");
        QVERIFY(canonicalPlace(place).isEmpty());
        QVERIFY(canonicalPlace({}).isEmpty());
    }

    void citySearch()
    {
        if (!QFileInfo::exists("/usr/share/gweather-locations/Locations.xml"))
            QSKIP("The offline city list is unavailable");
        QVERIFY(searchPlaces("").isEmpty());
        QVERIFY(searchPlaces("x").isEmpty());
        QVERIFY(searchPlaces(QString(200, 'a')).isEmpty());
        QVERIFY(searchPlaces("....").isEmpty());
        QVERIFY(searchPlaces("an").size() <= 12);
        const auto matches = searchPlaces(" OrLanDo,  FL ");
        QVERIFY(!matches.isEmpty());
        auto city = matches.first().toMap();
        QCOMPARE(city.value("zone"), "America/New_York");
        QCOMPARE(city.value("lat").toDouble(), 28.5383);
        QCOMPARE(city.value("lon").toDouble(), -81.3792);
        QCOMPARE(roundTrip(city), city);
        city["lat"] = 5;
        QVERIFY(canonicalPlace(city).isEmpty());
        const auto brazil = searchPlaces("sao paulo");
        QVERIFY(!brazil.isEmpty());
        QCOMPARE(brazil.first().toMap().value("zone"), "America/Sao_Paulo");
    }

    void ambiguousCitiesHaveDistinctLabelsAndIds()
    {
        if (!QFileInfo::exists("/usr/share/gweather-locations/Locations.xml"))
            QSKIP("The offline city list is unavailable");
        const auto cities = searchPlaces("London");
        QVERIFY(cities.size() >= 2);
        QSet<QString> labels, ids;
        for (const auto &place : cities) {
            labels.insert(place.toMap().value("label").toString());
            ids.insert(place.toMap().value("id").toString());
            QCOMPARE(roundTrip(place.toMap()), place.toMap());
        }
        QCOMPARE(labels.size(), cities.size());
        QCOMPARE(ids.size(), cities.size());
        QCOMPARE(searchPlaces("london"), cities);
    }
};

} // namespace

QTEST_GUILESS_MAIN(WeatherPlacesTest)
#include "weather_places_test.moc"
