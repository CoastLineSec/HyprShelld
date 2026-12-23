#include "weatherd/engine.h"
#include "weatherd/places.h"

#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld::Weather;

class LiveForecastTest : public QObject {
    Q_OBJECT
private slots:
    void publicLocation()
    {
        if (!qEnvironmentVariableIsSet("HYPRSHELLD_WEATHER_LIVE"))
            QSKIP("Set HYPRSHELLD_WEATHER_LIVE=met or openmeteo for one public forecast request.");
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QNetworkAccessManager network;
        {
            Engine engine(directory.path(), network);
            engine.setConditions({.online = true});
            engine.setAllowed(true);
            const auto response = engine.request({{"action","configure"},
                {"place", coordinates(52.52, 13.405)}, {"units", "metric"},
                {"provider", qEnvironmentVariable("HYPRSHELLD_WEATHER_LIVE")}});
            QVERIFY(response.value("ok").toBool());
            QTRY_VERIFY_WITH_TIMEOUT(!engine.snapshot().value("busy").toBool(), 30000);
            auto result = engine.snapshot();
            QVERIFY2(result.value("error").toString().isEmpty(), qPrintable(result.value("error").toString()));
            const auto state = result.value("state").toMap();
            QVERIFY(state.value("current").toMap().contains("temp"));
            QVERIFY(state.value("hourly").toList().size() >= 24);
            qInfo() << "Berlin" << state.value("provider").toString()
                    << state.value("hourly").toList().size() << "forecast periods";
        }
        Engine offline(directory.path(), network);
        offline.setAllowed(true);
        const auto result = offline.snapshot();
        QVERIFY(!result.value("busy").toBool());
        QVERIFY(result.value("state").toMap().value("current").toMap().contains("temp"));
    }
};
QTEST_GUILESS_MAIN(LiveForecastTest)
#include "weather_live_test.moc"
