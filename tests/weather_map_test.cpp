#include "weather/maps.h"

#include <QBuffer>
#include <QImage>
#include <QNetworkReply>
#include <QTest>
#include <QTimeZone>
#include <QUrlQuery>

using namespace HyprShelld::Weather;

namespace {
const QVariantMap area{{"south", 25.0}, {"west", -86.0}, {"north", 32.0}, {"east", -76.0}};

class Reply final : public QNetworkReply {
public:
    Reply(const QNetworkRequest &request, QByteArray body, QObject *parent)
        : QNetworkReply(parent), body_(std::move(body))
    {
        setUrl(request.url());
        setRequest(request);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0, this, [this] {
            if (isFinished()) return;
            emit readyRead();
            if (isFinished()) return;
            setFinished(true);
            emit finished();
        });
    }
    void abort() override
    {
        setFinished(true);
        setError(OperationCanceledError, "Cancelled");
        emit finished();
    }
    qint64 bytesAvailable() const override { return body_.size(); }
    qint64 readData(char *data, qint64 max) override
    {
        if (body_.isEmpty()) return -1;
        const auto count = qMin(max, body_.size());
        memcpy(data, body_.constData(), count);
        body_.remove(0, count);
        return count;
    }
private:
    QByteArray body_;
};

class Network final : public QNetworkAccessManager {
public:
    QList<QUrl> urls;
    QList<QByteArray> responses;
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        urls.append(request.url());
        return new Reply(request, responses.isEmpty() ? QByteArray{} : responses.takeFirst(), this);
    }
};

QByteArray png(int width, int height)
{
    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(Qt::blue);
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return buffer.data();
}

QString iso(qint64 t)
{
    return QDateTime::fromSecsSinceEpoch(t, QTimeZone::UTC).toString(Qt::ISODate);
}
} // namespace

class WeatherMapTest : public QObject {
    Q_OBJECT
private slots:
    void model()
    {
        Network network;
        MapEngine engine(network);
        const auto start = QDateTime::currentSecsSinceEpoch();
        network.responses = {
            QString("<Layer><Name>GDPS_15km_AirTemp_2m</Name>"
                    "<Dimension name='time'>%1/%2/PT1H</Dimension>"
                    "<Dimension name='reference_time' default='%3'/></Layer>")
                .arg(iso(start), iso(start + 7200), iso(start - 21600)).toUtf8(),
            png(105, 300), png(800, 480)};
        engine.request("temperature", area, start + 3100);
        QTRY_VERIFY_WITH_TIMEOUT(!engine.state()["busy"].toBool(), 6000);
        QCOMPARE(engine.state()["frame"].toLongLong(), start + 3600);
        QCOMPARE(engine.state()["times"].toList().size(), 3);
        QCOMPARE(engine.state()["issue"].toLongLong(), start - 21600);
        QVERIFY(engine.state()["legend"].toString().startsWith("data:image/png;base64,"));
        QCOMPARE(network.urls.size(), 3);
        const QUrlQuery query(network.urls.last());
        QCOMPARE(query.queryItemValue("BBOX"), "25.00000,-86.00000,32.00000,-76.00000");
        QCOMPARE(query.queryItemValue("TIME"), iso(start + 3600));
        engine.request("temperature", area, start + 3600);
        QCOMPARE(network.urls.size(), 3);
        QVERIFY(!engine.state()["busy"].toBool());
        engine.clear();
        QVERIFY(engine.state().isEmpty());
    }

    void radar()
    {
        Network network;
        MapEngine engine(network);
        const auto now = QDateTime::currentSecsSinceEpoch();
        const auto frame = now - 204;
        network.responses = {
            QString(R"({"features":[{"attributes":{"idp_subset":"CONUS","idp_validtime":%1}},)"
                    R"({"attributes":{"idp_subset":"HAWAII","idp_validtime":%2}}]})")
                .arg(QString::number(frame * 1000), QString::number(now * 1000)).toUtf8(), png(800, 480)};
        engine.request("radar", area, 0);
        QTRY_VERIFY(!engine.state()["busy"].toBool());
        QCOMPARE(engine.state()["frame"].toLongLong(), frame);
        QCOMPARE(network.urls.size(), 2);
        const QUrlQuery query(network.urls.last());
        QCOMPARE(query.queryItemValue("bbox"), "-86.00000,25.00000,-76.00000,32.00000");
        QCOMPARE(query.queryItemValue("time"), QString::number(frame * 1000));
    }

    void invalidAndCancel()
    {
        Network network;
        MapEngine engine(network);
        engine.request("temperature", {}, 0);
        engine.request("unknown", area, 0);
        engine.request("radar", {{"south", 0}, {"west", 1}, {"north", 10}, {"east", 9}}, 0);
        QVERIFY(!engine.state()["error"].toString().isEmpty());
        QVERIFY(network.urls.isEmpty());
        network.responses = {"<Layer/>"};
        engine.request("particles", area, 0);
        engine.clear();
        QCoreApplication::processEvents();
        QVERIFY(engine.state().isEmpty());
    }

    void badData()
    {
        Network network;
        MapEngine engine(network);
        network.responses = {"<html>not a forecast</html>"};
        engine.request("wind", area, 0);
        QTRY_VERIFY(!engine.state()["busy"].toBool());
        QVERIFY(!engine.state()["error"].toString().isEmpty());
        QVERIFY(!engine.state().contains("image"));
        QCOMPARE(network.urls.size(), 1);
    }

    void livePublicRegion()
    {
        if (!qEnvironmentVariableIsSet("HYPRSHELLD_TEST_LIVE_WEATHER_MAPS"))
            QSKIP("Set HYPRSHELLD_TEST_LIVE_WEATHER_MAPS to request public NOAA and ECCC map frames.");
        MapEngine engine;
        for (const auto *name : {"temperature", "wind", "precipitation", "particles", "radar"}) {
            engine.request(name, area, 0);
            QTRY_VERIFY_WITH_TIMEOUT(!engine.state()["busy"].toBool(), 60000);
            QVERIFY2(engine.state()["error"].toString().isEmpty(), name);
            QVERIFY(engine.state()["image"].toString().startsWith("data:image/png;base64,"));
            QVERIFY(engine.state()["frame"].toLongLong() > 0);
        }
    }
};

QTEST_GUILESS_MAIN(WeatherMapTest)
#include "weather_map_test.moc"
