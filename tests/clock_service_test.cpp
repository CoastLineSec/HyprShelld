#include "clockd/protocol.h"
#include "clockd/service.h"
#include "notificationd/banner_protocol.h"

#include <QDBusPendingReply>
#include <QDBusVirtualObject>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;
using namespace HyprShelld::Clock;

class Notifications final : public QDBusVirtualObject
{
public:
    QList<QVariantList> messages;
    bool accept = true;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.member() != "Notify")
            return false;
        messages.append(message.arguments());
        return bus.send(message.createReply(QVariant::fromValue(quint32(accept ? 42 : 0))));
    }
};

class ClockServiceTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir directory;
    QDBusConnection host = QDBusConnection::sessionBus();
    QDBusConnection app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "clock-app");
    QDBusConnection server =
        QDBusConnection::connectToBus(QDBusConnection::SessionBus, "clock-notifications");
    Notifications notifications;
    bool authorized = true;
    std::unique_ptr<Service> service;

    void launch()
    {
        service = std::make_unique<Service>(host, directory.path(), [this](const QString &sender, Peer role) {
            return authorized &&
                   sender == (role == Peer::Notifications ? server.baseService() : app.baseService());
        });
        QVERIFY(host.registerObject(busPath, service.get(),
                                    QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        service->setEnabled(true);
    }

    QVariantMap call(const QVariantMap &op)
    {
        auto msg = QDBusMessage::createMethodCall(busName, busPath, busName, "Request");
        msg << encode(op);
        QDBusPendingReply<QByteArray> reply = app.asyncCall(msg, 1500);
        QElapsedTimer time;
        time.start();
        while (!reply.isFinished() && time.elapsed() < 2000)
            QTest::qWait(5);
        if (!reply.isFinished() || reply.isError()) {
            QTest::qFail("Clock request failed", __FILE__, __LINE__);
            return {};
        }
        return QJsonDocument::fromJson(reply.value()).object().toVariantMap();
    }

    QVariantMap firstTimer() { return call({{"action", "read"}}).value("timers").toList().value(0).toMap(); }

private slots:
    void initTestCase()
    {
        QVERIFY(directory.isValid());
        QVERIFY(host.registerService(busName));
        QVERIFY(server.registerService(BannerProtocol::shellServer));
        QVERIFY(server.registerVirtualObject("/org/freedesktop/Notifications", &notifications));
        launch();
    }
    void gateAndRestart()
    {
        const QVariantMap start{{"action", "start"}, {"durationMs", 1000}, {"label", "Private label"}};
        authorized = false;
        QVERIFY(call(start).isEmpty());
        authorized = true;
        service->setEnabled(false);
        QVERIFY(call(start).value("unavailable").toBool());
        service->setEnabled(true);
        QCOMPARE(call(start).value("timers").toList().size(), 1);
        auto id = firstTimer().value("id");
        QVERIFY(!id.toString().isEmpty());
        QVERIFY(call({{"action", "delivered"}, {"id", id}}).isEmpty());
        service.reset();
        QTest::qWait(1100);
        notifications.accept = false;
        launch();
        QTRY_COMPARE(notifications.messages.size(), 1);
        QCOMPARE(firstTimer().value("status"), "finished");
        QVERIFY(firstTimer().value("pending").toBool());
        service.reset();
        notifications.accept = true;
        launch();
        QTRY_COMPARE(notifications.messages.size(), 2);
        QTRY_VERIFY(!firstTimer().value("pending", true).toBool());
        const auto msg = notifications.messages.last();
        QCOMPARE(msg[0].toString(), "Clock");
        QCOMPARE(msg[3].toString(), "Timer finished");
        QVERIFY(!msg[4].toString().contains("Private label"));
        service.reset();
        launch();
        QCOMPARE(firstTimer().value("id"), id);
        QCOMPARE(call({{"action", "dismiss"}, {"id", id}}).value("timers").toList().size(), 0);
        QTest::qWait(100);
        QCOMPARE(notifications.messages.size(), 2);
    }
    void noClientNeeded()
    {
        const auto initial = notifications.messages.size();
        QCOMPARE(call({{"action", "start"}, {"durationMs", 1000}}).value("timers").toList().size(), 1);
        QDBusConnection::disconnectFromBus("clock-app");
        QTRY_COMPARE_WITH_TIMEOUT(notifications.messages.size(), initial + 1, 3000);
    }
};
QTEST_GUILESS_MAIN(ClockServiceTest)
#include "clock_service_test.moc"
