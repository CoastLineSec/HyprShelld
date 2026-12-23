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
    QDBusConnection bar = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "clock-bar");
    QDBusConnection server =
        QDBusConnection::connectToBus(QDBusConnection::SessionBus, "clock-notifications");
    Notifications notifications;
    bool authorized = true;
    std::unique_ptr<Service> service;

    void launch()
    {
        service = std::make_unique<Service>(host, directory.path(), [this](const QString &sender, Peer role) {
            return authorized && sender == (role == Peer::Notifications ? server.baseService()
                                            : role == Peer::Bar         ? bar.baseService()
                                                                        : app.baseService());
        });
        QVERIFY(host.registerObject(busPath, service.get(),
                                    QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
        service->setEnabled(true);
    }

    QVariantMap call(const QVariantMap &op) { return send(app, op); }

    QVariantMap send(QDBusConnection bus, const QVariantMap &op)
    {
        auto msg = QDBusMessage::createMethodCall(busName, busPath, busName, "Request");
        msg << encode(op);
        QDBusPendingReply<QByteArray> reply = bus.asyncCall(msg, 1500);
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
    void missedAlarmActions()
    {
        const auto silent =
            call({{"action", "soundSave"}, {"tone", "silent"}, {"volume", 0}, {"ramp", false}});
        QCOMPARE(silent.value("sound").toMap().value("tone"), "silent");
        const auto invalid = call({{"action", "soundSave"},
                                   {"tone", "custom"},
                                   {"volume", 50},
                                   {"ramp", false},
                                   {"path", "https://example.invalid/sound.wav"}});
        QVERIFY(invalid.contains("error"));
        service.reset();
        auto now = Store::systemTime();
        now.utcMs -= 120000;
        const auto due = QDateTime::fromMSecsSinceEpoch(now.utcMs + 60000).time();
        Alarms seed(directory.path(), [now] { return now; });
        const auto result = seed.request({{"action", "alarmSave"},
                                          {"hour", due.hour()},
                                          {"minute", due.minute()},
                                          {"label", "Private appointment"}});
        QVERIFY(!result.contains("error"));
        const auto before = notifications.messages.size();
        launch();
        QTRY_COMPARE(notifications.messages.size(), before + 1);
        auto first = [this] { return call({{"action", "read"}}).value("alarms").toList().value(0).toMap(); };
        QTRY_VERIFY(!first().value("pending", true).toBool());
        QVERIFY(first().value("ringing").toBool());
        const auto args = notifications.messages.last();
        QCOMPARE(args.at(3).toString(), "Alarm");
        QVERIFY(!args.at(4).toString().contains("Private appointment"));
        service.reset();
        QTest::qWait(50);
        launch();
        QTRY_COMPARE(notifications.messages.size(), before + 2);
        QVERIFY(notifications.messages.last().last().toInt() < 60000);
        QVERIFY(server.unregisterService(BannerProtocol::shellServer));
        QVERIFY(server.registerService(BannerProtocol::shellServer));
        QTRY_COMPARE(notifications.messages.size(), before + 3);
        QVERIFY(notifications.messages.last().last().toInt() < 60000);
        QTest::qWait(50);
        auto signal = QDBusMessage::createTargetedSignal(host.baseService(), "/org/freedesktop/Notifications",
                                                         BannerProtocol::server, "ActionInvoked");
        signal << quint32(42) << QStringLiteral("snooze");
        QVERIFY(server.send(signal));
        QTRY_VERIFY(first().value("snoozed").toBool());
        const auto id = first().value("id");
        QVERIFY(call({{"action", "alarmDelivered"}, {"id", id}}).isEmpty());
        QVERIFY(!call({{"action", "alarmRemove"}, {"id", id}}).contains("error"));
    }

    void stopwatchPersistsSplits()
    {
        auto run = [this](const QString &action) {
            return call({{"action", action}}).value("stopwatch").toMap();
        };
        QCOMPARE(run("stopwatchStart").value("status"), "running");
        QTest::qWait(50);
        QCOMPARE(run("stopwatchLap").value("laps").toList().size(), 1);
        const auto paused = run("stopwatchPause");
        service.reset();
        launch();
        QCOMPARE(run("read"), paused);
        QCOMPARE(run("stopwatchReset").value("history").toList().size(), 1);
        QCOMPARE(run("stopwatchClear").value("history").toList().size(), 0);
    }

    void focusPrivacyAndTransitions()
    {
        const QVariantMap start{{"action", "focusStart"},
                                {"workMinutes", 1},
                                {"breakMinutes", 1},
                                {"rounds", 2},
                                {"quiet", true}};
        const QVariantMap query{{"action", "quiet"}};
        auto quiet = [&] { return send(server, query); };
        const QVariantMap yes{{"quiet", true}}, no{{"quiet", false}};
        QVERIFY(call(query).isEmpty());
        QVERIFY(send(server, start).isEmpty());
        QVERIFY(call({{"action", "focusDelivered"}}).isEmpty());
        QCOMPARE(quiet(), no);
        QVERIFY(!call(start).contains("error"));
        QCOMPARE(quiet(), yes);
        call({{"action", "focusPause"}});
        QCOMPARE(quiet(), no);
        service.reset();
        launch();
        QCOMPARE(quiet(), no);
        call({{"action", "focusResume"}});
        QCOMPARE(quiet(), yes);
        service->setEnabled(false);
        QCOMPARE(quiet(), no);
        service->setEnabled(true);
        call({{"action", "focusSkip"}});
        QCOMPARE(quiet(), no);
        call({{"action", "focusSkip"}});
        QCOMPARE(quiet(), yes);
        call({{"action", "focusStop"}});
        QCOMPARE(quiet(), no);
        service.reset();
        auto old = Store::systemTime();
        old.utcMs -= 65000;
        old.bootId = "previous-boot";
        Focus prior(directory.path(), [old] { return old; });
        QVERIFY(!prior.request(start).contains("error"));
        const auto before = notifications.messages.size();
        launch();
        QTRY_COMPARE(notifications.messages.size(), before + 1);
        QCOMPARE(notifications.messages.last().at(3).toString(), "Time for a break");
        QTRY_VERIFY(!call({{"action", "read"}}).value("focus").toMap().value("pending", true).toBool());
        QCOMPARE(quiet(), no);
        service.reset();
        launch();
        QCOMPARE(call({{"action", "focusStop"}}).value("focus").toMap().value("status"), "idle");
        QCOMPARE(notifications.messages.size(), before + 1);
    }

    void barControlsAreScoped()
    {
        const QVariantMap preset{{"action", "start"}, {"durationMs", 300000}, {"label", ""}};
        QVERIFY(send(bar, {{"action", "quiet"}}).isEmpty());
        QVERIFY(send(bar, {{"action", "stopwatchStart"}}).isEmpty());
        QVERIFY(send(bar, {{"action", "start"}, {"durationMs", 60001}, {"label", ""}}).isEmpty());
        QVERIFY(send(bar, {{"action", "start"}, {"durationMs", 60000}, {"label", "Personal"}}).isEmpty());
        QVERIFY(send(bar, {{"action", "alarmSave"}, {"hour", 8}, {"minute", 15}}).isEmpty());
        auto alarm = call({{"action", "alarmSave"},
                           {"hour", 8},
                           {"minute", 15},
                           {"label", "Personal"},
                           {"enabled", false}})
                         .value("alarms")
                         .toList()
                         .first()
                         .toMap();
        const auto id = alarm.value("id");
        const auto started = send(bar, preset);
        QVERIFY(!started.contains("sound"));
        QVERIFY(!started.contains("stopwatch"));
        QVERIFY(!started.value("focus").toMap().contains("quiet"));
        QVERIFY(!started.value("alarms").toList().first().toMap().contains("label"));
        QCOMPARE(started.value("timers").toList().size(), 1);
        auto timer = started.value("timers").toList().first().toMap();
        QVERIFY(!timer.contains("label"));
        QVERIFY(send(bar, {{"action", "remove"}, {"id", timer.value("id")}}).isEmpty());
        QVERIFY(send(bar, {{"action", "alarmDismiss"}, {"id", id}}).isEmpty());
        for (auto action : {"pause", "resume"}) {
            const auto response = send(bar, {{"action", action}, {"id", timer.value("id")}});
            QVERIFY(!response.contains("error"));
            QVERIFY(!response.contains("sound"));
            QVERIFY(!response.value("timers").toList().first().toMap().contains("label"));
        }
        QVERIFY(!call({{"action", "remove"}, {"id", timer.value("id")}}).contains("error"));
        QVERIFY(!call({{"action", "alarmRemove"}, {"id", id}}).contains("error"));
    }

    void unrelatedWarningDoesNotFailSave()
    {
        service.reset();
        QFile damaged(directory.filePath("stopwatch.json"));
        QVERIFY(damaged.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(damaged.write("{"), 1);
        damaged.close();
        launch();
        auto saved = call({{"action", "alarmSave"}, {"hour", 8}, {"minute", 15}, {"enabled", false}});
        QVERIFY(saved.contains("warning"));
        QVERIFY(!saved.contains("error"));
        QCOMPARE(saved.value("alarms").toList().size(), 1);
        auto id = saved.value("alarms").toList().first().toMap().value("id");
        QVERIFY(!call({{"action", "alarmRemove"}, {"id", id}}).contains("error"));
        QVERIFY(call({{"action", "stopwatchStart"}}).contains("error"));
        service.reset();
        QVERIFY(damaged.remove());
        launch();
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
