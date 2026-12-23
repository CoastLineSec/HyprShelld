#include "clock/world.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

using HyprShelld::Clock::WorldClock;

class WorldClockTest final : public QObject {
    Q_OBJECT

    static QVariantMap zone(const QString &id) { return {{"id", "zone:" + id}}; }
    static QDateTime utc(int hour) { return {QDate(2026, 6, 15), QTime(hour, 5), QTimeZone::UTC}; }
private slots:
    void cities()
    {
        QTemporaryDir dir;
        WorldClock clock(dir.filePath("world.json"));
        QVERIFY(!clock.search("").isEmpty());
        QVERIFY(clock.search("Z").isEmpty());
        QCOMPARE(clock.search("Asia/Kathmandu").first().toMap().value("id"), "zone:Asia/Kathmandu");
        if (!QFile::exists("/usr/share/gweather-locations/Locations.xml"))
            QSKIP("No offline city data");
        const auto places = clock.search("Orlando, FL");
        QVERIFY(!places.isEmpty());
        auto city = places.first().toMap();
        QVERIFY(city.value("id").toString().startsWith("c-"));
        city["zone"] = "UTC";
        city["label"] = "<img>";
        QVERIFY(clock.add(city));
        QVERIFY(!clock.add(city));
        QVERIFY(!clock.error().isEmpty());
        auto saved = clock.cities().first().toMap();
        QCOMPARE(saved.value("zone"), "America/New_York");
        QVERIFY(saved.value("label") != "<img>");
        QCOMPARE(clock.reading(0, utc(17)).value("day"), true);
        QCOMPARE(clock.reading(0, utc(4)).value("day"), false);
        city["lat"] = 0;
        QVERIFY(!clock.add(city));
    }

    void dateLineAndFractionalOffset()
    {
        QTemporaryDir dir;
        WorldClock clock(dir.filePath("world.json"));
        QVERIFY(clock.add(zone("Asia/Kathmandu")));
        QCOMPARE(clock.reading(0, utc(20)).value("minutes"), 110);
        QCOMPARE(clock.reading(0, utc(20)).value("offset"), 345);
        QCOMPARE(clock.reading(0, utc(20)).value("days"), 1);
        QCOMPARE(clock.reading(0, utc(20)).value("date"), "2026-06-16");
        QVERIFY(clock.add(zone("America/St_Johns")));
        QCOMPARE(clock.reading(1, utc(1)).value("offset"), -150);
        QCOMPARE(clock.reading(1, utc(1)).value("days"), -1);
        const auto east = utc(20).toTimeZone(QTimeZone("Pacific/Kiritimati"));
        QCOMPARE(clock.reading(0, east).value("offset"), -495);
        QVERIFY(clock.add(zone("Pacific/Honolulu")));
        QCOMPARE(clock.reading(2, east).value("days"), -1);
        QVERIFY(!clock.add(zone("../../Etc")));
        QVERIFY(clock.reading(-1, utc(20)).isEmpty());
        QVERIFY(clock.reading(3, utc(20)).isEmpty());
    }

    void daylightSaving()
    {
        QTemporaryDir dir;
        WorldClock clock(dir.filePath("world.json"));
        QVERIFY(clock.add(zone("America/New_York")));
        const QDateTime before(QDate(2026, 3, 8), QTime(6, 59), QTimeZone::UTC);
        QCOMPARE(clock.reading(0, before).value("minutes"), 119);
        QCOMPARE(clock.reading(0, before.addSecs(60)).value("minutes"), 180);
        QCOMPARE(clock.reading(0, before.addSecs(60)).value("offset"), -240);
    }

    void persistentOrderAndPreferences()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("world.json");
        WorldClock clock(path);
        QVERIFY(!clock.showWeather());
        QVERIFY(clock.add(zone("Europe/London")));
        QVERIFY(clock.add(zone("Asia/Tokyo")));
        QVERIFY(!clock.move(0, -1));
        QVERIFY(!clock.move(1, 1));
        QVERIFY(!clock.move(0, 9));
        QVERIFY(clock.move(1, -1));
        QVERIFY(clock.setAnalog(true));
        QVERIFY(clock.setWeather(true));
        QCOMPARE(QFile::permissions(path) & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions{});
        WorldClock saved(path);
        QVERIFY(saved.analog());
        QVERIFY(saved.showWeather());
        QCOMPARE(saved.cities(), clock.cities());
        QCOMPARE(saved.cities().first().toMap().value("zone"), "Asia/Tokyo");
        QVERIFY(!saved.remove(2));
        QVERIFY(saved.remove(0));
        QVERIFY(saved.remove(0));
        QVERIFY(!saved.showWeather());
        WorldClock empty(path);
        QVERIFY(empty.cities().isEmpty());
        QVERIFY(!empty.showWeather());
    }

    void invalidPreferencesAndFailedSave()
    {
        QTemporaryDir dir;
        QFile invalid(dir.filePath("bad"));
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        invalid.write(R"({"version":1,"cities":[],"weather":"yes","analog":false})");
        invalid.close();
        WorldClock clock(invalid.fileName());
        QVERIFY(!clock.showWeather());
        QVERIFY(!clock.error().isEmpty());
        WorldClock broken(invalid.fileName() + "/invalid.json");
        QVERIFY(!broken.add(zone("UTC")));
        QVERIFY(!broken.error().isEmpty());
        QVERIFY(broken.cities().isEmpty());
        QVERIFY(!broken.analog());
    }

    void protectIncompletePreferences_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<int>("visible");
        QTest::newRow("truncated") << QByteArray(R"({"version":1,"cities":[)") << 0;
        QTest::newRow("newer format") << QByteArray(R"({"version":2,"cities":[],"weather":true,"analog":false})") << 0;
        QTest::newRow("missing city") << QByteArray(R"({"version":1,"weather":false,"analog":false,
            "cities":[{"id":"zone:UTC"},{"id":"c-00000000000000000000","lat":0,"lon":0},{"id":"zone:Asia/Tokyo"}]})") << 2;
    }
    void protectIncompletePreferences()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(int, visible);
        QTemporaryDir dir;
        QFile file(dir.filePath("world.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
        WorldClock clock(file.fileName());
        QVERIFY(!clock.error().isEmpty());
        QCOMPARE(clock.cities().size(), visible);
        QVERIFY(!clock.setAnalog(true));
        QVERIFY(!clock.setWeather(true));
        QVERIFY(!clock.add(zone("Europe/Paris")));
        QVERIFY(!clock.remove(0));
        QVERIFY(!clock.move(0, 1));
        QCOMPARE(clock.cities().size(), visible);
        QVERIFY(!clock.analog());
        QVERIFY(!clock.showWeather());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), bytes);
    }
};

QTEST_GUILESS_MAIN(WorldClockTest)
#include "clock_world_test.moc"
