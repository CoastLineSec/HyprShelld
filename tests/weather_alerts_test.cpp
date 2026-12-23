#include "notificationd/banner_protocol.h"
#include "weatherd/alerts.h"
#include "weatherd/places.h"
#include "weatherd/protocol.h"
#include "weatherd/storage.h"

#include <QDBusArgument>
#include <QFile>
#include <QNetworkReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <cstring>

namespace {
using namespace HyprShelld::Weather;
namespace Banner = HyprShelld::BannerProtocol;
constexpr qint64 start = 1800000000;
const QString exampleEvent = "Example Watch";
const QString privateText = "Example city";

QString iso(qint64 seconds)
{
    return QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC).toString(Qt::ISODate);
}

QVariantMap alert(QString id = "urn:oid:a", QString type = "Alert", QString previous = {})
{
    QVariantMap fields{{"messageType", type}, {"status", "Actual"}, {"event", exampleEvent},
                       {"id", id}, {"sent", iso(start)}, {"effective", iso(start)},
                       {"expires", iso(start + 3600)}, {"severity", "Moderate"},
                       {"headline", "Watch issued for " + privateText}, {"areaDesc", privateText},
                       {"senderName", "NWS"}, {"description", "Details\nMore details"},
                       {"instruction", "An example instruction."}};
    if (!previous.isEmpty())
        fields["references"] = QVariantList{QVariantMap{{"identifier", previous}}};
    return fields;
}

QByteArray response(const QVariantList &alerts)
{
    QVariantList features;
    for (const auto &entry : alerts)
        features.append(QVariantMap{{"type", "Feature"}, {"properties", entry}});
    return encode({{"type", "FeatureCollection"}, {"features", features}});
}

class Reply final : public QNetworkReply {
public:
    Reply(const QNetworkRequest &request, QObject *parent) : QNetworkReply(parent)
    {
        setRequest(request);
        setUrl(request.url());
        open(ReadOnly | Unbuffered);
    }

    void complete(const QByteArray &body, int status = 200, QByteArray retry = {})
    {
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        if (!retry.isEmpty()) setRawHeader("Retry-After", retry);
        bytes = body;
        emit readyRead();
        setFinished(true);
        emit finished();
    }
    void abort() override { cancelled = true; }
    bool cancelled = false;
    qint64 bytesAvailable() const override { return bytes.size() + QIODevice::bytesAvailable(); }

private:
    qint64 readData(char *target, qint64 limit) override
    {
        const auto count = qMin(limit, bytes.size());
        if (count <= 0) return -1;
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

class Notices final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    QStringList titles;
    QString body;
    QVariantMap hints;
    bool fail = false;

public slots:
    quint32 Notify(QString, quint32, QString, QString summary, QString text, QStringList,
                   QVariantMap options, int)
    {
        titles.append(summary);
        body = text;
        hints = options;
        return fail ? 0 : quint32(titles.size());
    }
};

class WeatherAlertsTest final : public QObject {
    Q_OBJECT
    QProcess broker_;
    QDBusConnection bus_{"weather-notices"};
    Notices notices_;
    QVariantMap place_;
    QString id_;
    qint64 time_ = start;
    Alerts::Clock clock_ = [this] { return time_; };
    Alerts::PeerCheck trust_ = [this](const QDBusConnection &, const QString &name) {
        return name == bus_.baseService();
    };

    QVariantList items(const Alerts &alerts) const
    {
        return alerts.snapshot(id_).value("items").toList();
    }

private slots:
    void initTestCase()
    {
        // The only notification destination in this test is a private broker.
        broker_.start("dbus-daemon", {"--session", "--nofork", "--nopidfile", "--print-address=1"});
        QVERIFY(broker_.waitForReadyRead(5000));
        const auto address = broker_.readLine().trimmed();
        QVERIFY(address.startsWith("unix:"));
        bus_ = QDBusConnection::connectToBus(QString::fromUtf8(address), "weather-notices");
        QVERIFY(bus_.isConnected());
        QVERIFY(bus_.registerObject("/org/freedesktop/Notifications", &notices_, QDBusConnection::ExportAllSlots));
        QVERIFY(bus_.registerService(Banner::shellServer));
        place_ = coordinates(28.54, -81.38);
        id_ = place_.value("id").toString();
    }

    void cleanupTestCase()
    {
        QDBusConnection::disconnectFromBus("weather-notices");
        broker_.terminate();
        QVERIFY(broker_.waitForFinished(5000));
    }

    void init()
    {
        notices_.titles.clear();
        notices_.fail = false;
        time_ = start;
    }

    void requiresCoverageAndConsent()
    {
        QTemporaryDir directory;
        Network network;
        Alerts alerts(directory.path(), network, bus_, trust_, clock_);
        auto abroad = coordinates(51.5, -0.12);
        abroad["zone"] = "America/New_York";
        QVERIFY(!Alerts::supports(abroad));
        QVERIFY(!Alerts::supports(coordinates(0, 0)));
        QVERIFY(Alerts::supports(place_));
        QVERIFY(Alerts::supports(coordinates(21.31, -157.85)));
        alerts.setWatches({abroad, QVariantMap{}}, true);
        alerts.setWatches({place_}, false);
        alerts.tick();
        QVERIFY(network.requests.isEmpty());
        alerts.setWatches({place_, place_, abroad}, true);
        QCOMPARE(network.requests.size(), 1);
        auto *first = network.requests.first();
        QCOMPARE(first->url().toString(), "https://api.weather.gov/alerts/active?point=28.5400,-81.3800");
        QVERIFY(first->request().rawHeader("User-Agent").contains("HyprShelld"));
        QCOMPARE(first->request().rawHeader("Accept"), "application/geo+json");
        QCOMPARE(first->request().attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
                 int(QNetworkRequest::ManualRedirectPolicy));
        alerts.setWatches({place_}, false);
        QVERIFY(first->cancelled);
        first->complete(response({alert()}));
        QVERIFY(items(alerts).isEmpty());
        alerts.setWatches({place_}, true);
        QCOMPARE(network.requests.size(), 1);
        time_ += 30;
        alerts.tick();
        QCOMPARE(network.requests.size(), 2);
        network.requests.last()->complete(response({alert()}));
        QCOMPARE(items(alerts).size(), 1);
        QCOMPARE(alerts.snapshot(id_).value("notify"), false);
        QVERIFY(notices_.titles.isEmpty());
        alerts.setWatches({}, true);
        QVERIFY(!QFileInfo::exists(directory.filePath("alerts.json")));
        QCOMPARE(alerts.snapshot(id_).value("enabled"), false);
    }

    void activeUpdateWithdrawalAndExpiry()
    {
        QTemporaryDir directory;
        Network network;
        Alerts alerts(directory.path(), network, bus_, trust_, clock_);
        alerts.setWatches({place_}, true);
        auto update = alert("urn:oid:b", "Update", "urn:oid:a");
        update["severity"] = "Severe";
        update["ends"] = iso(start + 15);
        auto expired = alert("expired");
        expired["expires"] = iso(start - 1);
        auto test = alert("exercise");
        test["status"] = "Exercise";
        auto pending = alert("another");
        pending["onset"] = iso(start + 600);
        network.requests.last()->complete(response({pending, alert(), update, expired, test, pending}));
        QCOMPARE(items(alerts).size(), 2);
        const auto first = items(alerts).first().toMap();
        QCOMPARE(first.value("id"), "urn:oid:b");
        QCOMPARE(first.value("expires"), start + 15);
        QCOMPARE(first.value("link"), "https://api.weather.gov/alerts/urn:oid:b");
        QCOMPARE(first.value("description"), "Details\nMore details");
        QCOMPARE(first.value("instruction"), "An example instruction.");
        QCOMPARE(items(alerts).last().toMap().value("onset"), start + 600);
        time_ += 16;
        alerts.tick();
        QCOMPARE(items(alerts).size(), 1);
        time_ += 105;
        alerts.tick();
        QCOMPARE(network.requests.size(), 2);
        network.requests.last()->complete(response({alert("cancel", "Cancel", "another"), pending}));
        QVERIFY(items(alerts).isEmpty());
        QCOMPARE(alerts.snapshot(id_).value("stale"), false);
        QVERIFY(notices_.titles.isEmpty());
    }

    void groupedChangesOverlapAndRestart()
    {
        QTemporaryDir directory;
        Network network;
        auto first = place_;
        auto second = coordinates(28.56, -81.2);
        first["notify"] = second["notify"] = true;
        const auto feed = response({alert()});
        {
            Alerts alerts(directory.path(), network, bus_, trust_, clock_);
            alerts.setWatches({first, second}, true);
            QCOMPARE(network.requests.size(), 1);
            network.requests.last()->complete(feed);
            QTRY_COMPARE(notices_.titles, QStringList{exampleEvent});
            QVERIFY(!notices_.body.contains(privateText));
            QVERIFY(!notices_.body.contains("-81."));
            QCOMPARE(notices_.hints.value("transient"), true);
            QCOMPARE(notices_.hints.value("urgency").toInt(), 1);
            time_ += 29;
            alerts.tick();
            QCOMPARE(network.requests.size(), 1);
            ++time_;
            alerts.tick();
            QCOMPARE(network.requests.size(), 2);
            network.requests.last()->complete(feed);
            auto cache = QFileInfo(directory.filePath("alerts.json"));
            QTRY_COMPARE(readFile(cache.filePath(), 65536).value("delivered").toMap().size(), 1);
            QCOMPARE(notices_.titles.size(), 1);
            QVERIFY(!cache.permissions().testAnyFlags(QFile::ReadGroup | QFile::ReadOther));
        }
        Alerts alerts(directory.path(), network, bus_, trust_, clock_);
        alerts.setWatches({first, second}, true);
        QCOMPARE(network.requests.size(), 2);
        QCOMPARE(items(alerts).size(), 1);
        time_ = start + 120;
        alerts.tick();
        QCOMPARE(network.requests.size(), 3);
        auto revision = alert("b", "Update", "urn:oid:a");
        revision["headline"] = "Minor wording change";
        revision["sent"] = iso(time_);
        network.requests.last()->complete(response({revision}));
        QCoreApplication::processEvents();
        QCOMPARE(notices_.titles.size(), 1);

        time_ += 30;
        alerts.tick();
        QCOMPARE(network.requests.size(), 4);
        auto urgent = alert("c", "Update", "b");
        urgent["severity"] = "Extreme";
        network.requests.last()->complete(response({urgent, alert("unrelated")}));
        QTRY_COMPARE(notices_.titles.size(), 2);
        QVERIFY(notices_.titles.last().contains("2"));
        QCOMPARE(notices_.hints.value("urgency").toInt(), 2);
        time_ += 90;
        alerts.tick();
        QCOMPARE(network.requests.size(), 5);
        network.requests.last()->complete(response({urgent}));
        QCoreApplication::processEvents();
        QCOMPARE(notices_.titles.size(), 2);
    }

    void failureKeepsLastGoodDataAndBacksOff()
    {
        QTemporaryDir directory;
        Network network;
        Alerts alerts(directory.path(), network, bus_, trust_, clock_);
        alerts.setWatches({place_}, true);
        network.requests.last()->complete(response({alert()}));
        time_ += 120;
        alerts.tick();
        QCOMPARE(network.requests.size(), 2);
        network.requests.last()->complete("{}", 429, "600");
        QVERIFY(!alerts.snapshot(id_).value("error").toString().isEmpty());
        QCOMPARE(alerts.snapshot(id_).value("stale"), true);
        QCOMPARE(items(alerts).size(), 1);
        time_ += 599;
        alerts.tick();
        QCOMPARE(network.requests.size(), 2);
        ++time_;
        alerts.tick();
        QCOMPARE(network.requests.size(), 3);
        network.requests.last()->complete(response({QVariantMap{}}));
        QCOMPARE(items(alerts).size(), 1);
        time_ += 120;
        alerts.tick();
        QCOMPARE(network.requests.size(), 4);
        network.requests.last()->complete(QByteArray(512 * 1024 + 1, 'a'));
        QVERIFY(network.requests.last()->cancelled);
        QCOMPARE(items(alerts).size(), 1);
        time_ += 240;
        alerts.tick();
        QCOMPARE(network.requests.size(), 5);
        network.requests.last()->complete(response({}));
        QVERIFY(items(alerts).isEmpty());
        QCOMPARE(alerts.snapshot(id_).value("stale"), false);
        QVERIFY(alerts.snapshot(id_).value("error").toString().isEmpty());
    }

    void failedOrUntrustedNotificationIsNotMarkedDelivered()
    {
        QTemporaryDir directory;
        Network network;
        auto place = place_;
        place["notify"] = true;
        const auto data = response({alert()});
        {
            Alerts alerts(directory.path(), network, bus_, {}, clock_);
            alerts.setWatches({place}, true);
            network.requests.last()->complete(data);
            QVERIFY(!alerts.snapshot(id_).value("notificationError").toString().isEmpty());
            QVERIFY(notices_.titles.isEmpty());
        }
        time_ += 120;
        notices_.fail = true;
        Alerts alerts(directory.path(), network, bus_, trust_, clock_);
        alerts.setWatches({place}, true);
        QCOMPARE(network.requests.size(), 2);
        network.requests.last()->complete(data);
        QTRY_VERIFY(!alerts.snapshot(id_).value("notificationError").toString().isEmpty());
        QCOMPARE(notices_.titles.size(), 1);
        time_ += 120;
        notices_.fail = false;
        alerts.tick();
        QCOMPARE(network.requests.size(), 3);
        network.requests.last()->complete(data);
        QTRY_COMPARE(notices_.titles.size(), 2);
        QVERIFY(alerts.snapshot(id_).value("notificationError").toString().isEmpty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(WeatherAlertsTest)
#include "weather_alerts_test.moc"
