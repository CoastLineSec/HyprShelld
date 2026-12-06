#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTest>

namespace {
const QString service = QStringLiteral("org.freedesktop.Notifications");
const QString path = QStringLiteral("/org/freedesktop/Notifications");

void stop(QProcess &process)
{
    if (process.state() == QProcess::NotRunning)
        return;
    process.terminate();
    if (!process.waitForFinished(2000)) {
        process.kill();
        process.waitForFinished(2000);
    }
}
}

class CloseEvents : public QObject {
    Q_OBJECT

public:
    QList<std::pair<uint, uint>> closed;

public slots:
    void receive(uint id, uint reason) { closed.append({id, reason}); }
};

class NotificationDbusTest : public QObject {
    Q_OBJECT

    QProcess broker_;
    QProcess daemon_;
    QDBusConnection bus_{QStringLiteral("disconnected")};
    QString address_;
    QString program_;
    QProcessEnvironment environment_;
    CloseEvents events_;

    QDBusMessage call(const QString &method, const QVariantList &args = {})
    {
        QDBusMessage request = QDBusMessage::createMethodCall(service, path, service, method);
        request.setArguments(args);
        return bus_.call(request, QDBus::Block, 2000);
    }

    QDBusReply<uint> notify(uint replaces, const QString &summary, int timeout)
    {
        return call("Notify", {QStringLiteral("Test App"), replaces, QString(), summary,
                               QStringLiteral("Notification body"), QStringList(),
                               QVariantMap{{"urgency", QVariant::fromValue(uchar(1))}}, timeout});
    }

    bool startServer()
    {
        daemon_.start(program_, {"--bus-address", address_});
        return daemon_.waitForStarted(3000) && QTest::qWaitFor([this] {
            return bus_.interface()->isServiceRegistered(service).value();
        }, 3000);
    }

private slots:
    void initTestCase()
    {
        program_ = qEnvironmentVariable("HYPRSHELLD_TEST_NOTIFICATIOND");
        const QString config = qEnvironmentVariable("HYPRSHELLD_TEST_BUS_CONFIG");
        QVERIFY(!program_.isEmpty());
        QVERIFY(!config.isEmpty());

        broker_.start("dbus-daemon", {"--nofork", "--print-address=1", "--config-file=" + config});
        QVERIFY2(broker_.waitForStarted(3000), qPrintable(broker_.errorString()));
        QVERIFY2(broker_.canReadLine() || broker_.waitForReadyRead(3000),
                 broker_.readAllStandardError().constData());
        address_ = QString::fromUtf8(broker_.readLine()).trimmed();
        QVERIFY(address_.startsWith("unix:"));
        bus_ = QDBusConnection::connectToBus(address_, "notification-test");
        QVERIFY2(bus_.isConnected(), qPrintable(bus_.lastError().message()));
        environment_ = QProcessEnvironment::systemEnvironment();
        environment_.insert("DBUS_SESSION_BUS_ADDRESS", address_);
        environment_.insert("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent-notification-test");
        daemon_.setProcessEnvironment(environment_);
        QVERIFY(bus_.connect(service, path, service, "NotificationClosed",
                             &events_, SLOT(receive(uint,uint))));
    }

    void cleanup()
    {
        stop(daemon_);
        events_.closed.clear();
    }

    void requiresExplicitBus()
    {
        daemon_.start(program_, {});
        QVERIFY(daemon_.waitForStarted(3000));
        QVERIFY(daemon_.waitForFinished(3000));
        QCOMPARE(daemon_.exitStatus(), QProcess::NormalExit);
        QVERIFY(daemon_.exitCode() != 0);
        QVERIFY(!bus_.interface()->isServiceRegistered(service).value());
    }

    void respectsIncumbent()
    {
        using Interface = QDBusConnectionInterface;
        const auto result = bus_.interface()->registerService(
            service, Interface::DontQueueService, Interface::AllowReplacement);
        QVERIFY(result.isValid());
        QCOMPARE(result.value(), Interface::ServiceRegistered);
        daemon_.start(program_, {"--bus-address", address_});
        QVERIFY(daemon_.waitForStarted(3000));
        QVERIFY(daemon_.waitForFinished(3000));
        QCOMPARE(daemon_.exitStatus(), QProcess::NormalExit);
        QVERIFY(daemon_.exitCode() != 0);
        QCOMPARE(bus_.interface()->serviceOwner(service).value(), bus_.baseService());
        QVERIFY(bus_.unregisterService(service));
        QVERIFY(!bus_.interface()->isServiceRegistered(service).value());
    }

    void deliveryReplacementAndClose()
    {
        QVERIFY2(startServer(), daemon_.readAllStandardError().constData());
        const auto info = call("GetServerInformation");
        QCOMPARE(info.signature(), QStringLiteral("ssss"));
        QVERIFY(!info.arguments().first().toString().isEmpty());
        const QDBusReply<QStringList> capabilities = call("GetCapabilities");
        QVERIFY(capabilities.isValid());
        QVERIFY(!capabilities.value().contains("actions"));
        QVERIFY(!capabilities.value().contains("persistence"));

        const auto original = notify(0, "First title", 0);
        QVERIFY2(original.isValid(), qPrintable(original.error().message()));
        QVERIFY(original.value() > 0);
        const auto other = notify(0, "Other notification", 0);
        QVERIFY(other.isValid());
        QVERIFY(other.value() > 0 && other.value() != original.value());
        const auto replacement = notify(original.value(), "Changed title", 0);
        QVERIFY(replacement.isValid());
        QCOMPARE(replacement.value(), original.value());
        QCOMPARE(call("CloseNotification", {original.value()}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(events_.closed.size(), 1);
        QCOMPARE(events_.closed.front(), std::make_pair(original.value(), 3U));
        QCOMPARE(call("CloseNotification", {original.value()}).type(), QDBusMessage::ErrorMessage);

        QCOMPARE(call("CloseNotification", {other.value()}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(events_.closed.size(), 2);
        QCOMPARE(events_.closed.back(), std::make_pair(other.value(), 3U));
    }

    void replacementChangesExpiry()
    {
        QVERIFY2(startServer(), daemon_.readAllStandardError().constData());
        const auto original = notify(0, "Temporary", 550);
        QVERIFY(original.isValid());
        const auto permanent = notify(original.value(), "Keep until closed", 0);
        QVERIFY(permanent.isValid());
        QCOMPARE(permanent.value(), original.value());
        QTest::qWait(750);
        QVERIFY(events_.closed.isEmpty());
        const auto expiring = notify(original.value(), "Expire soon", 75);
        QVERIFY(expiring.isValid());
        QCOMPARE(expiring.value(), original.value());
        QTRY_COMPARE_WITH_TIMEOUT(events_.closed.size(), 1, 3000);
        QCOMPARE(events_.closed.front(), std::make_pair(original.value(), 1U));
        QCOMPARE(call("CloseNotification", {original.value()}).type(), QDBusMessage::ErrorMessage);
    }

    void rejectedReplacementPreservesExpiry()
    {
        QVERIFY2(startServer(), daemon_.readAllStandardError().constData());
        const auto original = notify(0, "Expire this", 450);
        QVERIFY(original.isValid());
        const auto invalid = notify(original.value(), "Invalid timeout", -2);
        QCOMPARE(invalid.error().type(), QDBusError::InvalidArgs);
        const auto oversized = notify(original.value(), QString(32769, QLatin1Char('x')), 0);
        QCOMPARE(oversized.error().type(), QDBusError::LimitsExceeded);
        QTRY_COMPARE_WITH_TIMEOUT(events_.closed.size(), 1, 3000);
        QCOMPARE(events_.closed.front(), std::make_pair(original.value(), 1U));

        const auto stale = notify(original.value(), "Retired ID", 0);
        QCOMPARE(stale.error().type(), QDBusError::InvalidArgs);
        const auto fresh = notify(0, "New notification", 0);
        QVERIFY(fresh.isValid());
        QVERIFY(fresh.value() > 0 && fresh.value() != original.value());
    }

    void capacityAllowsReplacementAndRecovery()
    {
        QVERIFY2(startServer(), daemon_.readAllStandardError().constData());
        QSet<uint> ids;
        for (int i = 0; i < 256; ++i) {
            const auto reply = notify(0, "Active", 0);
            QVERIFY2(reply.isValid(), qPrintable(reply.error().message()));
            QVERIFY(reply.value() > 0 && !ids.contains(reply.value()));
            ids.insert(reply.value());
        }
        QCOMPARE(notify(0, "Full", 0).error().type(), QDBusError::LimitsExceeded);
        const uint existing = *ids.constBegin();
        const auto replaced = notify(existing, "Still active", 0);
        QVERIFY(replaced.isValid());
        QCOMPARE(replaced.value(), existing);
        QCOMPARE(notify(0, "Still full", 0).error().type(), QDBusError::LimitsExceeded);

        QCOMPARE(call("CloseNotification", {existing}).type(), QDBusMessage::ReplyMessage);
        const auto fresh = notify(0, "Fits now", 0);
        QVERIFY(fresh.isValid());
        QVERIFY(fresh.value() > 0 && !ids.contains(fresh.value()));
        QCOMPARE(notify(0, "Full again", 0).error().type(), QDBusError::LimitsExceeded);
        QTRY_COMPARE(events_.closed.size(), 1);
        QCOMPARE(events_.closed.front(), std::make_pair(existing, 3U));
    }

    void libnotifyClient()
    {
        QVERIFY2(startServer(), daemon_.readAllStandardError().constData());
        const auto sender = QStandardPaths::findExecutable("notify-send");
        QVERIFY2(!sender.isEmpty(), "This integration test requires libnotify's notify-send");
        QProcess client;
        client.setProcessEnvironment(environment_);
        client.start(sender, {"--print-id", "--expire-time=0", "Original", "First body"});
        QVERIFY(client.waitForFinished(4000));
        QCOMPARE(client.exitCode(), 0);
        bool valid = false;
        const uint id = client.readAllStandardOutput().trimmed().toUInt(&valid);
        QVERIFY(valid && id > 0);

        client.start(sender, {"--print-id", "--wait", "--expire-time=0",
                              "--replace-id", QString::number(id), "Updated", "Second body"});
        QVERIFY2(client.waitForReadyRead(4000), client.readAllStandardError().constData());
        QCOMPARE(client.readLine().trimmed(), QByteArray::number(id));
        QCOMPARE(client.state(), QProcess::Running);
        QCOMPARE(call("CloseNotification", {id}).type(), QDBusMessage::ReplyMessage);
        QVERIFY(client.waitForFinished(4000));
        QCOMPARE(client.exitStatus(), QProcess::NormalExit);
        QCOMPARE(client.exitCode(), 0);
        QTRY_COMPARE(events_.closed.size(), 1);
        QCOMPARE(events_.closed.front(), std::make_pair(id, 3U));
    }

    void cleanupTestCase()
    {
        stop(daemon_);
        QDBusConnection::disconnectFromBus("notification-test");
        stop(broker_);
    }
};

QTEST_GUILESS_MAIN(NotificationDbusTest)
#include "notification_dbus_test.moc"
