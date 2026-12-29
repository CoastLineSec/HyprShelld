#include "weatherd/places.h"

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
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
    void replacesCatalogDuringSearch()
    {
        // Keep the installed catalogue read-only. Only a child in a mount
        // namespace sees this synthetic directory as its data source.
        const auto location = qEnvironmentVariable("HYPRSHELLD_TEST_CITY_DIRECTORY");
        if (location.isEmpty()) {
            const auto bwrap = QStandardPaths::findExecutable("bwrap");
            if (bwrap.isEmpty())
                QSKIP("Catalogue replacement needs a private mount namespace");
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            QProcess child;
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("HYPRSHELLD_TEST_CITY_DIRECTORY", dir.path());
            child.setProcessEnvironment(env);
            child.setProcessChannelMode(QProcess::MergedChannels);
            child.start(bwrap, {"--ro-bind", "/", "/", "--bind", dir.path(), dir.path(),
                                "--ro-bind", dir.path(), "/usr/share/gweather-locations",
                                "--", QCoreApplication::applicationFilePath(), "replacesCatalogDuringSearch"});
            QVERIFY(child.waitForFinished(10000));
            const auto log = child.readAll();
            if (log.startsWith("bwrap:") && log.contains("Operation not permitted"))
                QSKIP("Mount namespaces are disabled");
            QVERIFY2(child.exitStatus() == QProcess::NormalExit && !child.exitCode(), log.constData());
            return;
        }
        // Create only inside a fresh temporary directory, even if the
        // test environment was inherited.
        const auto publish = [&](const QByteArray &name) {
            QSaveFile file(location + "/Locations.xml");
            const auto xml = QByteArray(R"(<gweather format="1.0"><region><country><city><name>)")
                + name + "</name><coordinates>5 6</coordinates></city></country></region></gweather>";
            return file.open(QIODevice::WriteOnly) && file.write(xml) == xml.size() && file.commit();
        };
        QVERIFY(!QFileInfo::exists(location + "/Locations.xml"));
        QVERIFY(searchPlaces("Exampleton").isEmpty());
        QVERIFY(publish("Exampleton"));
        const auto matches = searchPlaces("Exampleton");
        QCOMPARE(matches.size(), 1);
        QVERIFY(!canonicalPlace(matches.first().toMap()).isEmpty());
        QVERIFY(publish("Newexample"));
        QCOMPARE(searchPlaces("Newexample").size(), 1);
        QVERIFY(searchPlaces("Exampleton").isEmpty());
        QVERIFY(canonicalPlace(matches.first().toMap()).isEmpty());
    }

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
