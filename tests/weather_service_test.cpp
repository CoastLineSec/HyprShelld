#include "weatherd/engine.h"
#include "weatherd/places.h"
#include "weatherd/protocol.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QTest>

#include <cstring>
#include <unistd.h>

namespace {

using namespace HyprShelld::Weather;
using HyprShelld::SyncConditions;

const SyncConditions online{.online = true, .meteringKnown = true, .powerKnown = true};
const QVariantMap refresh{{"action", "refresh"}};
const QVariantMap forget{{"action", "forget"}};
const QByteArray modified("Wed, 23 Dec 2020 01:15:08 GMT");

QVariantMap configure(double lat = 28.5, QString units = "metric", QString provider = "met")
{
    return {{"action", "configure"}, {"place", coordinates(lat, -81.3)},
            {"units", units}, {"provider", provider}};
}

QByteArray forecast(double temp = 23)
{
    const auto now = QDateTime::currentDateTimeUtc();
    const auto start = QDateTime(now.date(), QTime(now.time().hour(), 0), QTimeZone::UTC);
    QJsonArray rows;
    for (int i = 0; i < 26; ++i) {
        const QJsonObject instant{{"details", QJsonObject{{"air_temperature", temp}}}};
        const QJsonObject period{{"summary", QJsonObject{{"symbol_code", "fair_day"}}}};
        rows.append(QJsonObject{{"time", start.addSecs(i * 3600).toString(Qt::ISODate)},
                                {"data", QJsonObject{{"instant", instant}, {"next_1_hours", period}}}});
    }
    return QJsonDocument(QJsonObject{{"properties", QJsonObject{{"timeseries", rows}}}}).toJson();
}

// Keep completion under test control even after cancellation. A queued
// result can arrive after the next city's request is already in flight.
class Reply final : public QNetworkReply {
public:
    Reply(const QNetworkRequest &request, QObject *parent) : QNetworkReply(parent)
    {
        setRequest(request);
        setUrl(request.url());
        open(ReadOnly | Unbuffered);
    }

    void complete(int status, const QByteArray &body = {}, NetworkError error = NoError)
    {
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        if (error != NoError)
            setError(error, "private diagnostic");
        setRawHeader("Last-Modified", modified);
        if (status == 429)
            setRawHeader("Retry-After", "1800");
        bytes = body;
        emit readyRead();
        if (aborted)
            setError(OperationCanceledError, "cancelled");
        setFinished(true);
        emit finished();
    }

    void abort() override { aborted = true; }
    bool aborted = false;
    qint64 bytesAvailable() const override { return bytes.size() + QIODevice::bytesAvailable(); }

private:
    qint64 readData(char *target, qint64 limit) override
    {
        const auto count = qMin(limit, bytes.size());
        if (count <= 0)
            return -1;
        std::memcpy(target, bytes.constData(), size_t(count));
        bytes.remove(0, count);
        return count;
    }
    QByteArray bytes;
};

class Network final : public QNetworkAccessManager {
public:
    QList<Reply *> requests;
private:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        auto *reply = new Reply(request, this);
        requests.append(reply);
        return reply;
    }
};

QVariantMap state(const Engine &engine)
{
    return engine.snapshot().value("state").toMap();
}

QVariantMap current(const Engine &engine)
{
    return state(engine).value("current").toMap();
}

QVariantMap readObject(const QString &path)
{
    QFile file(path);
    return file.open(QFile::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object().toVariantMap()
                                      : QVariantMap{};
}

void writeObject(const QString &path, const QVariantMap &data)
{
    QFile file(path);
    QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
    const auto body = encode(data);
    QCOMPARE(file.write(body), body.size());
}

class WeatherServiceTest final : public QObject {
    Q_OBJECT
private slots:
    void savedCitySurvivesCatalogRemoval()
    {
        QTemporaryDir dir;
        Network network;
        auto city = coordinates(28.5, -81.3);
        const QString id = "c-0123456789abcdabcdef";
        city["id"] = id;
        city["name"] = "Sample";
        city["label"] = "Sample, Region";
        city["zone"] = "America/New_York";
        QVERIFY(canonicalPlace(city).isEmpty());
        const auto second = coordinates(45, -81.3);
        auto prefs = configure();
        prefs["place"] = city;
        prefs["places"] = QVariantList{city, second};
        prefs["alertWatches"] = QVariantMap{{id, true}};
        prefs["outlookWatches"] = QVariantMap{{id, true}};
        const auto path = dir.filePath("settings.json");
        writeObject(path, prefs);
        Engine engine(dir.path(), network);
        engine.setPins({id});
        engine.setConditions(online);
        engine.setAllowed(true);
        QCOMPARE(state(engine).value("place").toMap(), city);
        QVERIFY(engine.background() && engine.notifications());
        for (const auto key : {"alerts", "outlook"}) {
            const auto watch = state(engine).value(key).toMap();
            QCOMPARE(watch.value("enabled"), true);
            QCOMPARE(watch.value("notify"), true);
        }
        QVERIFY(network.requests.size() >= 3);
        QVERIFY(state(engine).value("pinned").toMap().contains(id));
        QVERIFY(engine.request(configure(47)).value("ok").toBool());
        auto selection = configure(0, "imperial");
        selection["place"] = QVariantMap{{"id", id}, {"lat", 0}, {"name", "Changed"}};
        QVERIFY(engine.request(selection).value("ok").toBool());
        QCOMPARE(state(engine).value("place").toMap(), city);
        QCOMPARE(readObject(path).value("alertWatches"), prefs.value("alertWatches"));
        QCOMPARE(readObject(path).value("outlookWatches"), prefs.value("outlookWatches"));
        city["id"] = "c-12345678901234567890";
        selection["place"] = city;
        QVERIFY(!engine.request(selection).value("ok").toBool());
    }

    void partialRecoveryKeepsValidPlaces()
    {
        QTemporaryDir dir;
        Network network;
        const auto path = dir.filePath("settings.json");
        const auto copy = dir.filePath("settings.previous.json");
        auto prefs = configure();
        const auto first = coordinates(45, -81.3);
        QVariantList list{first, first, 42};
        const QVariantMap city{{"id", "c-0123456789abcdabcdef"}, {"lat", 28.5}, {"lon", -81.3},
                               {"name", "Example"}, {"label", "Sample"}, {"zone", "Unknown/Zone"}};
        for (const auto key : {"id", "lat", "lon", "name", "label"}) {
            auto bad = city;
            bad[key] = key == QString("id") ? "c-../../invalid" : "bad\ntext";
            list.append(bad);
        }
        list.append(city);
        for (int i = 0; i < 15; ++i) list.append(coordinates(i, 0));
        prefs["places"] = list;
        prefs["units"] = "unknown";
        writeObject(path, prefs);
        Engine engine(dir.path(), network);
        engine.setAllowed(true);
        QCOMPARE(state(engine).value("places").toList().size(), 16);
        QCOMPARE(state(engine).value("place").toMap(), first);
        QCOMPARE(state(engine).value("places").toList().at(1).toMap().value("zone"), "America/New_York");
        QCOMPARE(state(engine).value("units").toString(),
                 QLocale().measurementSystem() == QLocale::ImperialUSSystem ? "imperial" : "metric");
        QVERIFY(!engine.snapshot().value("error").toString().isEmpty());
        QVERIFY(!engine.request(configure(45, "unknown")).value("ok").toBool());
        QVERIFY(engine.request({{"action", "clearCache"}}).value("ok").toBool());
        QCOMPARE(readObject(path), prefs);
        QVERIFY(!QFileInfo::exists(copy));
        QVERIFY(engine.request({{"action", "pause"}, {"paused", true}}).value("ok").toBool());
        QCOMPARE(readObject(copy), prefs);
        QVERIFY(engine.request({{"action", "remove"}, {"id", first.value("id")}}).value("ok").toBool());
        QVERIFY(!QFileInfo::exists(copy));
    }

    void emptySettingsAreNotDamage()
    {
        QTemporaryDir dir;
        Network network;
        for (const bool present : {false, true}) {
            if (present)
                writeObject(dir.filePath("settings.json"), {});
            Engine engine(dir.path(), network);
            engine.setAllowed(true);
            QCOMPARE(state(engine).value("configured"), false);
            QVERIFY(engine.snapshot().value("error").toString().isEmpty());
            QVERIFY(engine.request({{"action", "clearCache"}}).value("ok").toBool());
            QCOMPARE(QFileInfo::exists(dir.filePath("settings.json")), present);
            QVERIFY(!QFileInfo::exists(dir.filePath("settings.previous.json")));
        }
    }

    void damagedPreferences_data()
    {
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<bool>("unreadable");
        QTest::newRow("malformed") << QByteArray("{") << false;
        QTest::newRow("array") << QByteArray("[]") << false;
        QTest::newRow("oversize") << QByteArray(65537, 'z') << false;
        QTest::newRow("no places") << QByteArray(R"({"provider":"met","places":[]})") << false;
        QTest::newRow("provider") << encode(configure(40, "metric", "other")) << false;
        QTest::newRow("unreadable") << encode(configure()) << true;
    }

    void damagedPreferences()
    {
        QFETCH(QByteArray, body);
        QFETCH(bool, unreadable);
        if (unreadable && geteuid() == 0) QSKIP("A privileged reader bypasses file permissions");
        QTemporaryDir dir;
        Network network;
        const auto copy = dir.filePath("settings.previous.json");
        writeObject(copy, {{"previous", true}});
        const auto alerts = dir.filePath("alerts.json");
        const auto outlook = dir.filePath("outlook.json");
        const QVariantMap marker{{"marker", 1}};
        writeObject(alerts, marker);
        writeObject(outlook, marker);
        QFile file(dir.filePath("settings.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(body), body.size());
        file.close();
        if (unreadable) QVERIFY(file.setPermissions({}));
        Engine engine(dir.path(), network);
        engine.setConditions(online);
        engine.setAllowed(true);
        engine.tick();
        QCOMPARE(engine.snapshot().value("ok"), true);
        QCOMPARE(state(engine).value("configured"), false);
        QVERIFY(!engine.snapshot().value("error").toString().isEmpty());
        QVERIFY(network.requests.isEmpty());
        QCOMPARE(readObject(alerts), marker);
        QCOMPARE(readObject(outlook), marker);
        QVERIFY(engine.request(configure(47)).value("ok").toBool());
        QCOMPARE(state(engine).value("configured"), true);
        QFile backup(copy);
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.readAll(), body);
        QVERIFY(!(backup.permissions() & (QFile::ReadGroup | QFile::ReadOther)));
        const auto orphan = dir.filePath("openmeteo-p-01234567890123456789.json");
        const auto unrelated = dir.filePath("met-mine.json");
        writeObject(orphan, marker);
        writeObject(unrelated, marker);
        QVERIFY(engine.request(forget).value("ok").toBool());
        QVERIFY(!QFileInfo::exists(copy));
        QVERIFY(!QFileInfo::exists(orphan));
        QCOMPARE(readObject(unrelated), marker);
    }

    void recoverHardLinkedSettingsWithoutChangingOtherName()
    {
        QTemporaryDir dir;
        Network network;
        const auto path = dir.filePath("settings.json");
        const auto other = dir.filePath("other.json");
        const auto previous = dir.filePath("settings.previous.json");
        const auto original = configure(40, "metric", "unknown");
        writeObject(path, original);
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup));
        QVERIFY(::link(QFile::encodeName(path), QFile::encodeName(other)) == 0);
        const auto permissions = QFile::permissions(other);
        Engine engine(dir.path(), network);
        engine.setAllowed(true);
        QCOMPARE(engine.request(configure()).value("ok"), true);
        QCOMPARE(readObject(other), original);
        QCOMPARE(QFile::permissions(other), permissions);
        QCOMPARE(readObject(previous), original);
        QVERIFY(!QFile::permissions(previous).testFlag(QFile::ReadGroup));
        QVERIFY(readObject(path) != original);
        writeObject(other, {});
        QCOMPARE(readObject(previous), original);
    }

    void preserveOriginalOnFailedRecovery()
    {
        QTemporaryDir dir;
        Network network;
        const auto path = dir.filePath("settings.json");
        const auto initial = configure(40, "metric", "other");
        writeObject(path, initial);
        QVERIFY(QDir().mkdir(dir.filePath("settings.previous.json")));
        Engine engine(dir.path(), network);
        engine.setAllowed(true);
        QCOMPARE(engine.request(configure()).value("ok"), false);
        QCOMPARE(readObject(path), initial);
        QVERIFY(network.requests.isEmpty());
    }

    void onlyRequestsSelectedPlace()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Network network;
        Engine engine(dir.path(), network);
        engine.setConditions(online);
        QCOMPARE(engine.request(configure()).value("ok"), false);
        engine.setAllowed(true);
        engine.tick();
        engine.request(refresh);
        QCOMPARE(state(engine).value("configured"), false);
        QCOMPARE(engine.request(configure(100)).value("ok"), false);
        QCOMPARE(engine.request(configure(30, "unknown")).value("ok"), false);
        QCOMPARE(engine.request(configure(30, "metric", "other")).value("ok"), false);
        QVERIFY(network.requests.isEmpty());

        QCOMPARE(engine.request(configure()).value("ok"), true);
        QCOMPARE(network.requests.size(), 1);
        const auto request = network.requests.first()->request();
        QCOMPARE(request.url().toString(), "https://api.met.no/weatherapi/locationforecast/2.0/complete?lat=28.5000&lon=-81.3000");
        QVERIFY(request.rawHeader("User-Agent").contains("HyprShelld"));
        QCOMPARE(request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
                 int(QNetworkRequest::ManualRedirectPolicy));
        QVERIFY(!request.hasRawHeader("Authorization"));
        QVERIFY(!request.hasRawHeader("Cookie"));
        for (int i = 0; i < 10; ++i) {
            engine.tick();
            QCOMPARE(engine.request(refresh).value("busy"), true);
        }
        QCOMPARE(network.requests.size(), 1);
        network.requests.first()->complete(200, forecast());
        QCOMPARE(current(engine).value("temp"), 23.);
        QVERIFY(engine.cached().isEmpty()); // Coordinates never leave Weather for the world clock.
        QVERIFY(!current(engine).value("timeLabel").toString().isEmpty());
        QVERIFY(state(engine).value("hourly").toList().size() >= 24);
        QCOMPARE(state(engine).value("stale"), false);
        QCOMPARE(engine.request(configure(28.5, "imperial")).value("ok"), true);
        QCOMPARE(state(engine).value("units"), "imperial");
        engine.request(refresh);
        QCOMPARE(network.requests.size(), 1);
        engine.setAllowed(false);
        QVERIFY(state(engine).isEmpty());
    }

    void changedCityCancelsOldResults()
    {
        QTemporaryDir dir;
        Network network;
        Engine engine(dir.path(), network);
        engine.setConditions(online);
        engine.setAllowed(true);
        engine.request(configure());
        engine.request(configure(44));
        QCOMPARE(network.requests.size(), 2);
        QVERIFY(network.requests.first()->aborted);
        network.requests.first()->complete(200, forecast(-20));
        QCOMPARE(engine.snapshot().value("busy"), true);
        QVERIFY(engine.snapshot().value("error").toString().isEmpty());
        QVERIFY(current(engine).isEmpty());
        network.requests.last()->complete(200, forecast(31));
        QCOMPARE(current(engine).value("temp"), 31.);
        QCOMPARE(state(engine).value("place").toMap(), coordinates(44, -81.3));
        engine.request(configure(44, "metric", "openmeteo"));
        QCOMPARE(network.requests.size(), 3);
        QVERIFY(current(engine).isEmpty());
        QCOMPARE(network.requests.last()->url().host(), "api.open-meteo.com");
        engine.request(forget);
        QVERIFY(network.requests.last()->aborted);
        network.requests.last()->complete(200, forecast());
        QCOMPARE(state(engine).value("configured"), false);
        QVERIFY(current(engine).isEmpty());
        QVERIFY(readObject(dir.filePath("settings.json")).isEmpty());
        QVERIFY(QDir(dir.path()).entryList({"met-*.json", "openmeteo-*.json"}, QDir::Files).isEmpty());
    }

    void sleepPauseAndPowerRestrictions()
    {
        QTemporaryDir dir;
        Network network;
        Engine engine(dir.path(), network);
        engine.setConditions(online);
        engine.setAllowed(true);
        engine.request(configure());
        QCOMPARE(network.requests.size(), 1);
        engine.setConditions({.sleeping = true});
        QVERIFY(network.requests.last()->aborted);
        network.requests.last()->complete(200, forecast());
        engine.request(refresh);
        auto restricted = online;
        restricted.online = false;
        engine.setConditions(restricted);
        restricted = online;
        restricted.metered = true;
        engine.setConditions(restricted);
        restricted = online;
        restricted.powerSaver = true;
        engine.setConditions(restricted);
        restricted = online;
        restricted.lowBattery = true;
        engine.setConditions(restricted);
        QCOMPARE(network.requests.size(), 1);
        engine.setConditions(online);
        QCOMPARE(network.requests.size(), 2);
        engine.request({{"action", "pause"}, {"paused", true}});
        QVERIFY(network.requests.last()->aborted);
        network.requests.last()->complete(200, forecast());
        engine.request(refresh);
        engine.tick();
        QCOMPARE(network.requests.size(), 2);
        QCOMPARE(state(engine).value("paused"), true);
        engine.request({{"action", "pause"}, {"paused", false}});
        QCOMPARE(network.requests.size(), 3);
        engine.setAllowed(false);
        QVERIFY(network.requests.last()->aborted);
        network.requests.last()->complete(200, forecast());
        QVERIFY(state(engine).isEmpty());
    }

    void ignoresRedirectedStorage()
    {
        QTemporaryDir dir, other;
        Network network;
        const auto foreign = other.filePath("settings.json");
        const auto original = configure();
        writeObject(foreign, original);
        const auto persisted = readObject(foreign);
        QVERIFY(QFile::link(foreign, dir.filePath("settings.json")));
        QVERIFY(QFile::link(other.path(), dir.filePath("alias")));
        for (const auto &location : {dir.path(), dir.filePath("alias")}) {
            Engine engine(location, network);
            engine.setConditions(online);
            engine.setAllowed(true);
            QCOMPARE(state(engine).value("configured"), false);
            QCOMPARE(engine.request(configure(44)).value("ok"), false);
            QCOMPARE(readObject(foreign), persisted);
            QVERIFY(network.requests.isEmpty());
        }
    }

    void independentPinsAndReordering()
    {
        QTemporaryDir dir;
        Network network;
        Engine engine(dir.path(), network);
        engine.setConditions(online);
        engine.setAllowed(true);
        const auto first = coordinates(28.5,-81.3).value("id").toString();
        const auto second = coordinates(44,-81.3).value("id").toString();
        engine.request(configure());
        engine.setPins({first});
        engine.request(configure(44));
        QCOMPARE(network.requests.size(),2);
        QVERIFY(!network.requests.first()->aborted);
        network.requests.last()->complete(200,forecast(4));
        network.requests.first()->complete(200,forecast(29));
        QCOMPARE(current(engine).value("temp"),4);
        const auto pin = state(engine).value("pinned").toMap().value(first).toMap();
        QCOMPARE(pin.value("current").toMap().value("temp"),29);
        QCOMPARE(engine.request({{"action","move"},{"id",second},{"offset",-1}}).value("ok"),true);
        QCOMPARE(state(engine).value("places").toList().first().toMap().value("id"),second);
        engine.setPins({});
        engine.request(configure());
        QCOMPARE(current(engine).value("temp"),29);
        QCOMPARE(network.requests.size(),2);
        engine.request({{"action","remove"},{"id",first}});
        QCOMPARE(current(engine).value("temp"),4);
        QCOMPARE(engine.request({{"action","select"},{"id",first}}).value("ok"),false);
        engine.request({{"action","pause"},{"paused",true}});
        engine.request({{"action","clearCache"}});
        QVERIFY(current(engine).isEmpty());
        Engine restarted(dir.path(),network);
        restarted.setAllowed(true);
        QCOMPARE(state(restarted).value("places").toList().size(),1);
        QVERIFY(current(restarted).isEmpty());
        restarted.request({{"action","remove"},{"id",second}});
        QVERIFY(!state(restarted).value("configured").toBool());
    }

    void clockReadsOnlySavedCityConditions()
    {
        if (!QFileInfo::exists("/usr/share/gweather-locations/Locations.xml"))
            QSKIP("The offline city list is unavailable");
        const auto first = searchPlaces("Orlando, FL").value(0).toMap();
        const auto second = searchPlaces("Tokyo").value(0).toMap();
        const auto firstId = first.value("id").toString();
        const auto secondId = second.value("id").toString();
        QVERIFY(!firstId.isEmpty() && !secondId.isEmpty());
        QTemporaryDir dir;
        Network network;
        Engine engine(dir.path(), network);
        engine.setConditions(online);
        engine.setAllowed(true);
        auto config = configure();
        config["place"] = first;
        QVERIFY(engine.request(config).value("ok").toBool());
        QCOMPARE(network.requests.size(), 1);
        QVERIFY(engine.cached().isEmpty());
        network.requests.last()->complete(200, forecast(25));
        const QVariantMap reading{{"temp", 25.}, {"icon", "partly-cloudy"}, {"isDay", true},
                                  {"condition", "Mainly clear"}};
        const QVariantMap summary{{"current", reading}, {"provider", "met"}, {"units", "metric"},
                                  {"stale", false}};
        QCOMPARE(engine.cached(), QVariantMap({{firstId, summary}}));
        config["place"] = second;
        config["units"] = "imperial";
        QVERIFY(engine.request(config).value("ok").toBool());
        QCOMPARE(network.requests.size(), 2);
        network.requests.last()->complete(200, forecast(5));

        const auto path = dir.filePath("met-" + firstId + ".json");
        auto cached = readObject(path);
        cached["updated"] = QDateTime::currentSecsSinceEpoch() - 15000;
        cached["next"] = QDateTime::currentSecsSinceEpoch() - 10;
        writeObject(path, cached);
        const auto before = engine.snapshot();
        const auto saved = engine.cached();
        QCOMPARE(saved.size(), 2);
        QCOMPARE(saved.value(firstId).toMap().value("current"), reading);
        QCOMPARE(saved.value(firstId).toMap().value("units"), "imperial");
        QCOMPARE(saved.value(firstId).toMap().value("stale"), true);
        QCOMPARE(saved.value(secondId).toMap().value("current").toMap().value("temp"), 5.);
        QCOMPARE(engine.cached(), saved);
        QCOMPARE(engine.snapshot(), before);
        QCOMPARE(readObject(path), cached);
        QCOMPARE(network.requests.size(), 2);

        engine.request({{"action", "pause"}, {"paused", true}});
        QVERIFY(engine.cached().isEmpty());
        engine.request({{"action", "pause"}, {"paused", false}});
        QCOMPARE(engine.cached(), saved);
        engine.setAllowed(false);
        QVERIFY(engine.cached().isEmpty());
        engine.setAllowed(true, false);
        QCOMPARE(engine.cached(), saved);
        QCOMPARE(network.requests.size(), 2);
        engine.request({{"action", "remove"}, {"id", firstId}});
        QVERIFY(!engine.cached().contains(firstId));
        engine.request({{"action", "clearCache"}});
        QVERIFY(engine.cached().isEmpty());
        QCOMPARE(network.requests.size(), 2);
    }

    void monitoringIsExplicitAndCanRunWithoutAWindow()
    {
        QTemporaryDir dir;
        Network network;
        {
            Engine engine(dir.path(), network);
            engine.setAllowed(true);
            engine.request(configure());
            QVERIFY(!engine.background());
            QVERIFY(!engine.notifications());
            engine.request({{"action","alerts"},{"enabled",true},{"notify",false}});
            QVERIFY(engine.background());
            QVERIFY(!engine.notifications());
        }
        Engine engine(dir.path(),network);
        QVERIFY(engine.background());
        network.requests.clear();
        engine.setConditions(online);
        engine.setAllowed(true,false);
        QCOMPARE(network.requests.size(),1);
        QCOMPARE(network.requests.first()->url().host(),"api.weather.gov");
        engine.request({{"action","pause"},{"paused",true}});
        QVERIFY(network.requests.first()->aborted);
        QVERIFY(!engine.background());
        engine.request(forget);
        QVERIFY(!engine.background());
    }

    void privateCacheAndRefreshCadence()
    {
        QTemporaryDir dir;
        Network network;
        const auto path = dir.filePath("met-" + coordinates(28.5,-81.3).value("id").toString() + ".json");
        {
            Engine engine(dir.path(), network);
            engine.setConditions(online);
            engine.setAllowed(true);
            engine.request(configure());
            QCOMPARE(network.requests.size(), 1);
            network.requests.first()->complete(200, forecast());
        }
        for (const auto &name : {path, dir.filePath("settings.json")}) {
            QVERIFY(QFileInfo::exists(name));
            const auto flags = QFile::permissions(name);
            QVERIFY(!flags.testAnyFlags(QFile::ReadGroup | QFile::WriteGroup
                                        | QFile::ReadOther | QFile::WriteOther));
        }
        auto cache = readObject(path);
        QVERIFY(cache.value("next").toLongLong() - cache.value("updated").toLongLong() >= 10800);
        {
            Engine engine(dir.path(), network);
            engine.setConditions(online);
            engine.setAllowed(true);
            QCOMPARE(current(engine).value("temp"), 23.);
            engine.request(refresh);
            QCOMPARE(network.requests.size(), 1);
        }
        cache["updated"] = QDateTime::currentSecsSinceEpoch() - 15000;
        cache["next"] = QDateTime::currentSecsSinceEpoch() - 1;
        writeObject(path, cache);
        {
            Engine engine(dir.path(), network);
            engine.setConditions(online);
            engine.setAllowed(true);
            QCOMPARE(state(engine).value("stale"), true);
            QCOMPARE(network.requests.size(), 2);
            QCOMPARE(network.requests.last()->request().rawHeader("If-Modified-Since"), modified);
            network.requests.last()->complete(304);
            QCOMPARE(current(engine).value("temp"), 23.);
            QCOMPARE(state(engine).value("stale"), false);
        }
        cache["key"] = "different-location";
        writeObject(path, cache);
        Engine engine(dir.path(), network);
        engine.setConditions(online);
        engine.setAllowed(true);
        QVERIFY(current(engine).isEmpty());
        QCOMPARE(network.requests.size(), 3);
        QVERIFY(!network.requests.last()->request().hasRawHeader("If-Modified-Since"));
    }

    void rejectsFailedUpdates_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("offline") << 0 << QByteArray{};
        QTest::newRow("malformed") << 200 << QByteArray("{");
        QTest::newRow("oversized") << 200 << QByteArray(2 * 1024 * 1024 + 1, 'x');
        QTest::newRow("redirect") << 302 << forecast();
        QTest::newRow("quota") << 429 << forecast();
    }

    void rejectsFailedUpdates()
    {
        QFETCH(int, status);
        QFETCH(QByteArray, bytes);
        QTemporaryDir dir;
        Network network;
        Engine engine(dir.path(), network);
        engine.setConditions(online);
        engine.setAllowed(true);
        engine.request(configure());
        QCOMPARE(network.requests.size(), 1);
        auto *reply = network.requests.last();
        reply->complete(status, bytes, status ? QNetworkReply::NoError : QNetworkReply::HostNotFoundError);
        if (bytes.size() > 2 * 1024 * 1024)
            QVERIFY(reply->aborted);
        QVERIFY(current(engine).isEmpty());
        QVERIFY(!engine.snapshot().value("error").toString().isEmpty());
        QVERIFY(!encode(engine.snapshot()).contains("private diagnostic"));
        engine.request(refresh);
        engine.tick();
        QCOMPARE(network.requests.size(), 1);
        const auto files = QDir(dir.path()).entryList({"met-*.json", "openmeteo-*.json"}, QDir::Files);
        QCOMPARE(files.size(), 1);
        const auto path = dir.filePath(files.first());
        const auto cache = readObject(path);
        QVERIFY(cache.value("retry").toLongLong() > QDateTime::currentSecsSinceEpoch());
        QVERIFY(!cache.contains("body"));
        QVERIFY(!QFile::permissions(path).testAnyFlags(QFile::ReadGroup | QFile::ReadOther));
        Engine restarted(dir.path(), network);
        restarted.setConditions(online);
        restarted.setAllowed(true);
        restarted.request(refresh);
        QCOMPARE(network.requests.size(), 1);
        QVERIFY(current(restarted).isEmpty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(WeatherServiceTest)
#include "weather_service_test.moc"
