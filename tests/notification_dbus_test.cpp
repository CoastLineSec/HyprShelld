#include "notificationd/banner_protocol.h"
#include "clockd/protocol.h"
#include "qml/HyprShelld/Client/notification_banner_client.h"
#include "qml/HyprShelld/Client/notification_receiver_info.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QSet>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTest>
#include <QUuid>

namespace {
const QString service = QStringLiteral("org.freedesktop.Notifications");
const QString path = QStringLiteral("/org/freedesktop/Notifications");
const QString configName = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString historyProperty = QStringLiteral("NotificationHistoryEnabled");

QVariant field(QAbstractItemModel *model, int row, const QByteArray &role)
{
    return model->data(model->index(row, 0), model->roleNames().key(role));
}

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

class HistoryConfig final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Config1")
    Q_PROPERTY(bool NotificationHistoryEnabled MEMBER enabled)
    Q_PROPERTY(bool HideLockScreenNotifications MEMBER hidden)
public:
    bool enabled = false;
    bool hidden = true;

    bool publish(QDBusConnection &bus)
    {
        return bus.registerObject(configPath, this, QDBusConnection::ExportAllProperties)
            && bus.registerService(configName);
    }

    bool setEnabled(const QDBusConnection &bus, bool value)
    {
        enabled = value;
        auto signal = QDBusMessage::createSignal(configPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                 QStringLiteral("PropertiesChanged"));
        signal << configName << QVariantMap{{historyProperty, value}} << QStringList();
        return bus.send(signal);
    }
};

class FocusClock final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Clock1")
public:
    explicit FocusClock(const QString &address)
        : bus(QDBusConnection::connectToBus(address, QUuid::createUuid().toString())) {}
    ~FocusClock() override { QDBusConnection::disconnectFromBus(bus.name()); }

    bool publish()
    {
        return bus.registerObject(HyprShelld::Clock::busPath, this,
                                  QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)
            && bus.registerService(HyprShelld::Clock::busName);
    }

    QDBusConnection bus;
    QByteArray response = HyprShelld::Clock::encode({{"quiet", true}});
    QList<QByteArray> requests;

signals:
    void Changed();

public slots:
    QByteArray Request(const QByteArray &request)
    {
        requests.append(request);
        return response;
    }
};

class PreviewFixture final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.NotificationCenter1")
public:
    QStringList fields;
public slots:
    QStringList GetLockPreview() const { return fields; }
};

class CloseEvents : public QObject {
    Q_OBJECT

public:
    QList<std::pair<uint, uint>> closed;
    QList<std::pair<uint, QString>> invoked;
    int presentationMessages = 0;
    struct Delivery { uint id; QString version; bool critical; bool fresh; };
    QList<Delivery> deliveries;

public slots:
    void delivery(uint id, const QString &version, bool critical, bool fresh)
    {
        deliveries.append({id, version, critical, fresh});
    }
    void receive(uint id, uint reason) { closed.append({id, reason}); }
    void action(uint id, const QString &key) { invoked.append({id, key}); }
    void observeBanner(uint, const QString &, const QString &, const QString &) { ++presentationMessages; }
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
    HistoryConfig config_;

    QDBusMessage call(const QString &method, const QVariantList &args = {})
    {
        QDBusMessage request = QDBusMessage::createMethodCall(service, path, service, method);
        request.setArguments(args);
        return bus_.call(request, QDBus::Block, 2000);
    }

    QDBusReply<uint> notify(uint replaces, const QString &summary, int timeout, const QVariantMap &hints = {})
    {
        return call("Notify", {QStringLiteral("Test App"), replaces, QString(), summary,
                               QStringLiteral("Notification body"), QStringList(),
                               hints, timeout});
    }

    QDBusMessage mailNotice(const QString &destination, uint replaces = 0) const
    {
        auto request = QDBusMessage::createMethodCall(destination, path, service, QStringLiteral("Notify"));
        request << QStringLiteral("Emaild") << replaces << QString() << QStringLiteral("Three new messages")
                << QStringLiteral("Private subject")
                << QStringList{"opaque1", "Open", "opaque2", "Mark read", "opaque3", "Archive"}
                << QVariantMap{{"transient", true}} << 15000;
        return request;
    }

    bool startServer(const QString &configAddress = {})
    {
        QStringList arguments{QStringLiteral("--bus-address"), address_};
        if (!configAddress.isEmpty())
            arguments << QStringLiteral("--config-bus-address") << configAddress;
        daemon_.start(program_, arguments);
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
        qputenv("DBUS_SESSION_BUS_ADDRESS", address_.toUtf8());
        qunsetenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS");
        environment_ = QProcessEnvironment::systemEnvironment();
        environment_.insert("DBUS_SESSION_BUS_ADDRESS", address_);
        environment_.insert("HYPRSHELLD_TEST_RENDERER_PID", QString::number(QCoreApplication::applicationPid()));
        environment_.insert("HYPRSHELLD_TEST_EMAIL_PID", QString::number(QCoreApplication::applicationPid()));
        environment_.insert("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent-notification-test");
        daemon_.setProcessEnvironment(environment_);
        QVERIFY(bus_.connect(service, path, service, "ActionInvoked",
                             &events_, SLOT(action(uint,QString))));
        QVERIFY(bus_.connect(service, path, service, "NotificationClosed",
                             &events_, SLOT(receive(uint,uint))));
    }

    void cleanup()
    {
        stop(daemon_);
        daemon_.setProcessEnvironment(environment_);
        if (bus_.interface()->serviceOwner(configName).value() == bus_.baseService())
            bus_.unregisterService(configName);
        bus_.unregisterObject(configPath);
        config_.enabled = false;
        config_.hidden = true;
        events_.closed.clear();
        events_.invoked.clear();
        if (bus_.interface()->serviceOwner(service).value() == bus_.baseService())
            bus_.unregisterService(service);
        if (bus_.interface()->serviceOwner(HyprShelld::BannerProtocol::renderer).value() == bus_.baseService())
            bus_.unregisterService(HyprShelld::BannerProtocol::renderer);
        qunsetenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS");
        qunsetenv("HYPRSHELLD_TEST_NOTIFICATION_PID");
    }

    void lockPreviewRejectsOrdinaryClients()
    {
        QVERIFY(startServer());
        QVERIFY(notify(0, "Visible only to the allowed renderer", 0).isValid());
        using namespace HyprShelld::BannerProtocol;
        auto request = QDBusMessage::createMethodCall(service, controlPath, control, lockPreview);
        const auto reply = bus_.call(request, QDBus::Block, 1000);
        QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(reply.errorName(), QStringLiteral("org.freedesktop.DBus.Error.AccessDenied"));
    }

    void appCapabilitiesIndependentOfLockConsent()
    {
        QVERIFY(config_.publish(bus_));
        QVERIFY(startServer());
        const auto capabilities = [&]() { return QDBusReply<QStringList>(call("GetCapabilities")).value(); };
        const QStringList expected{"body", "actions"};
        QCOMPARE(capabilities(), expected);
        config_.hidden = false;
        QCOMPARE(capabilities(), expected);
        QVERIFY(bus_.unregisterService(configName));
        QCOMPARE(capabilities(), expected);
    }

    void lockLabelValidatesConsentAndEscapesText()
    {
        using namespace HyprShelld::BannerProtocol;
        PreviewFixture provider;
        provider.fields = {QStringLiteral("2"), QStringLiteral("Calendar"), QStringLiteral("At <noon> & $TIME"),
                           QStringLiteral("First\nsecond\t") + QString(512, u'X')};
        QVERIFY(config_.publish(bus_));
        QVERIFY(bus_.registerObject(controlPath, &provider, QDBusConnection::ExportAllSlots));
        QVERIFY(bus_.registerService(service));
        const auto render = [&]() -> QByteArray {
            QProcess helper;
            auto env = environment_;
            env.insert("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_);
            env.insert("DBUS_SESSION_BUS_ADDRESS", address_);
            helper.setProcessEnvironment(env);
            helper.start(qEnvironmentVariable("HYPRSHELLD_TEST_LOCK_PREVIEW"),
                         {"350", "12", "Sans", "123456"});
            if (!helper.waitForStarted(2000) || !QTest::qWaitFor([&] { return helper.state() == QProcess::NotRunning; }, 2000))
                return "HELPER_FAILED";
            return helper.readAllStandardOutput();
        };
        QCOMPARE(render(), "&#160;\n");
        config_.hidden = false;
        const auto visible = render();
        QVERIFY2(visible.contains("2 notifications") && visible.contains("Calendar"), visible.constData());
        QVERIFY(visible.contains("At &lt;noon&gt; &amp; &#36;TIME"));
        QVERIFY(visible.contains("First second") && visible.contains(QStringLiteral("…").toUtf8()));
        QCOMPARE(visible.count('\n'), 3);
        provider.fields = QStringList{"1", "Notes", "Updated", "Short replacement"};
        QVERIFY(render().contains("Short replacement"));
        provider.fields.clear();
        QCOMPARE(render(), "&#160;\n");
        provider.fields = QStringList{"1", "Notes", "Pending", "Private"};
        config_.hidden = true;
        QCOMPARE(render(), "&#160;\n");
        QVERIFY(bus_.unregisterService(configName));
        QCOMPARE(render(), "&#160;\n");
        QVERIFY(bus_.unregisterService(service));
        config_.hidden = false;
        QVERIFY(bus_.registerService(configName));
        QCOMPARE(render(), "&#160;\n");
        bus_.unregisterObject(controlPath);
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
        QVERIFY(capabilities.value().contains("actions"));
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

    void fixedIdsAvoidHistoryDuplicates()
    {
        using namespace HyprShelld;
        config_.enabled = true;
        QVERIFY(config_.publish(bus_));
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available() && renderer.historyEnabled());
        for (int round = 0; round < 2; ++round) {
            QCOMPARE(notify(2593, "Volume", 0).value(), 2593u);
            QTRY_COMPARE(renderer.activeCount(), 1);
            QCOMPARE(renderer.historyCount(), 0);
            QCOMPARE(notify(2593, "Volume updated", 115).value(), 2593u);
            QTRY_COMPARE(renderer.historyCount(), 1);
            QCOMPARE(field(renderer.historyEntries(), 0, "entrySummary").toString(), "Volume updated");
        }
        const auto first = notify(0, "Old", 0);
        QVERIFY(first.isValid());
        stop(daemon_);
        QTRY_VERIFY(!renderer.available());
        QVERIFY(startServer());
        const auto next = notify(0, "New", 0);
        QVERIFY(next.isValid() && next.value() != first.value());
    }

    void capacityProtectsCriticalAndShellNotices()
    {
        using namespace HyprShelld;
        daemon_.start(program_, {"--shell"});
        QVERIFY(daemon_.waitForStarted(3000));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(service).value());
        const auto critical = notify(0, "Alarm", -1, {{"urgency", QVariant::fromValue(quint8(2))}});
        const auto oldest = notify(0, "Oldest", 0);
        QVERIFY(critical.isValid() && oldest.isValid());
        for (int i = 2; i < 256; ++i)
            QVERIFY(notify(0, "Active", 0).isValid());
        QCOMPARE(notify(oldest.value(), "Updated", 0).value(), oldest.value());
        QVERIFY(notify(0, "More", 0).isValid());
        QTRY_COMPARE(events_.closed.size(), 1);
        QCOMPARE(events_.closed.first(), std::make_pair(oldest.value(), 1U));
        const QDBusReply<uint> internal = bus_.call(mailNotice(BannerProtocol::shellServer));
        QVERIFY(internal.isValid());
        QCOMPARE(events_.closed.size(), 1);
        QTest::qWait(5200);
        QCOMPARE(call("CloseNotification", {critical.value()}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(call("CloseNotification", {internal.value()}).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
        const auto unrelated = notify(internal.value(), "Another", 0);
        QVERIFY(unrelated.isValid() && unrelated.value() != internal.value());
        QTRY_COMPARE(events_.closed.size(), 2); // The critical close frees one application slot.
        QCOMPARE(events_.closed.last(), std::make_pair(critical.value(), 3U));
    }

    void criticalCapacityExpiresOnlyApplicationEntries()
    {
        using namespace HyprShelld;
        config_.enabled = true;
        QVERIFY(config_.publish(bus_));
        daemon_.start(program_, {"--shell"});
        QVERIFY(daemon_.waitForStarted(3000));
        qputenv("HYPRSHELLD_TEST_NOTIFICATION_PID", QByteArray::number(daemon_.processId()));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(service).value());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available() && renderer.historyEnabled());
        const QDBusReply<uint> internal = bus_.call(mailNotice(BannerProtocol::shellServer));
        QVERIFY(internal.isValid());
        const QVariantMap critical{{"urgency", QVariant::fromValue(quint8(2))}};
        const auto first = notify(0, "First alarm", -1, critical);
        const auto second = notify(0, "Second alarm", -1, critical);
        QVERIFY(first.isValid() && second.isValid());
        for (int i = 2; i < 256; ++i)
            QVERIFY(notify(0, "Active", -1, critical).isValid());

        const auto routine = notify(0, "Routine", 0);
        QVERIFY(routine.isValid());
        QTRY_COMPARE(renderer.historyCount(), 1);
        QCOMPARE(field(renderer.historyEntries(), 0, "entrySummary").toString(), "First alarm");
        QVERIFY(notify(0, "Alarm", -1, critical).isValid());
        QVERIFY(notify(0, "More", -1, critical).isValid());
        QTRY_COMPARE(events_.closed.size(), 3);
        QCOMPARE(events_.closed.at(0), std::make_pair(first.value(), 1U));
        QCOMPARE(events_.closed.at(1), std::make_pair(routine.value(), 1U));
        QCOMPARE(events_.closed.at(2), std::make_pair(second.value(), 1U));
        QTRY_COMPARE(renderer.activeCount(), 257);
        QCOMPARE(call("CloseNotification", {internal.value()}).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
    }

    void actionsBoundToDeliveryOwnerAndCurrentRenderer()
    {
        using namespace HyprShelld;
        config_.enabled = true;
        QVERIFY(config_.publish(bus_));
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available() && renderer.historyEnabled());
        const QDBusReply<QStringList> caps = call("GetCapabilities");
        QVERIFY(caps.value().contains("actions"));

        CloseEvents observer;
        const auto otherName = QUuid::createUuid().toString();
        {
            auto other = QDBusConnection::connectToBus(address_, otherName);
            QVERIFY(other.connect(service, path, service, "ActionInvoked", &observer, SLOT(action(uint,QString))));
            const QDBusReply<uint> delivered = bus_.call(mailNotice(service));
            QVERIFY(delivered.isValid());
            const uint id = delivered.value();
            QTRY_COMPARE(renderer.notificationId(), id);
            const QString firstToken = renderer.actionToken();
            QVERIFY(!firstToken.isEmpty());
            const QStringList labels{"Open", "Mark read", "Archive"};
            QCOMPARE(renderer.actionLabels(), labels);
            QCOMPARE(field(&renderer, 0, "entryActionLabels").toStringList(), labels);
            QCOMPARE(field(&renderer, 0, "entryActionToken").toString(), firstToken);

            auto forge = QDBusMessage::createMethodCall(service, BannerProtocol::controlPath,
                                                       BannerProtocol::control, BannerProtocol::invokeAction);
            forge << id << firstToken << 1U;
            QCOMPARE(other.call(forge).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
            auto close = QDBusMessage::createMethodCall(service, path, service, "CloseNotification");
            close << id;
            QCOMPARE(other.call(close).errorName(), "org.freedesktop.DBus.Error.AccessDenied");

            const QDBusReply<uint> replaced = bus_.call(mailNotice(service, id));
            QCOMPARE(replaced.value(), id);
            QTRY_VERIFY(!renderer.actionToken().isEmpty() && renderer.actionToken() != firstToken);
            renderer.invokeAction(firstToken, 1);
            renderer.dismissBanner(firstToken);
            const QString second = renderer.actionToken();
            renderer.invokeAction(second, -1);
            renderer.invokeAction(second, 3);
            renderer.setEnabled(false);
            QVERIFY(renderer.actionToken().isEmpty() && renderer.actionLabels().isEmpty());
            QCOMPARE(renderer.activeCount(), 0);
            renderer.invokeAction(second, 1);
            renderer.setEnabled(true);
            QTRY_VERIFY(renderer.available());
            QCOMPARE(renderer.activeCount(), 1);
            QCOMPARE(renderer.notificationId(), 0U);
            const auto latest = field(&renderer, 0, "entryActionToken").toString();
            QVERIFY(!latest.isEmpty() && latest != second);
            const QDBusReply<uint> separate = other.call(mailNotice(service, id));
            QVERIFY(separate.isValid() && separate.value() != id);
            auto remove = QDBusMessage::createMethodCall(service, path, service, "CloseNotification");
            remove << separate.value();
            QCOMPARE(other.call(remove).type(), QDBusMessage::ReplyMessage);
            QTRY_COMPARE(events_.closed.size(), 1);
            events_.closed.clear();
            renderer.invokeAction(second, 0);
            renderer.invokeAction(latest, 2);
            renderer.invokeAction(latest, 2);
            QTRY_COMPARE(events_.invoked.size(), 1);
            QCOMPARE(events_.invoked.front(), std::make_pair(id, QStringLiteral("opaque3")));
            QTRY_COMPARE(events_.closed.size(), 1);
            QCOMPARE(events_.closed.front(), std::make_pair(id, 2U));
            QTRY_COMPARE(renderer.activeCount(), 0);
            QCOMPARE(renderer.historyCount(), 0);
            QVERIFY(observer.invoked.isEmpty());

            const QDBusReply<uint> disconnected = other.call(mailNotice(service));
            QVERIFY(disconnected.isValid());
            QTRY_COMPARE(renderer.notificationId(), disconnected.value());
        }
        QDBusConnection::disconnectFromBus(otherName);
        QTRY_VERIFY(renderer.actionLabels().isEmpty() && renderer.actionToken().isEmpty());
        QCOMPARE(renderer.activeCount(), 1);
        QCOMPARE(renderer.summary(), QStringLiteral("Three new messages"));
        QCOMPARE(field(&renderer, 0, "entryActionLabels").toStringList(), QStringList{});
        QCOMPARE(renderer.historyCount(), 0);
        QCOMPARE(events_.invoked.size(), 1);
    }

    void batteryWarningsRequireConfigd_data()
    {
        QTest::addColumn<bool>("verified");
        QTest::newRow("configd") << true;
        QTest::newRow("other process") << false;
    }

    void batteryWarningsRequireConfigd()
    {
        using namespace HyprShelld;
        QFETCH(bool, verified);
        auto env = environment_;
        env.remove("HYPRSHELLD_TEST_EMAIL_PID");
        env.remove("HYPRSHELLD_TEST_CONFIG_PID");
        env.remove("HYPRSHELLD_TEST_CLOCK_PID");
        if (verified)
            env.insert("HYPRSHELLD_TEST_CONFIG_PID", QString::number(QCoreApplication::applicationPid()));
        daemon_.setProcessEnvironment(env);
        daemon_.start(program_, {"--shell"});
        QVERIFY(daemon_.waitForStarted(3000));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(BannerProtocol::shellServer).value());
        auto request = QDBusMessage::createMethodCall(BannerProtocol::shellServer, path, service, "Notify");
        request << QStringLiteral("HyprShelld") << 0u << QString() << QStringLiteral("Critical battery")
                << QStringLiteral("Connect power") << QStringList{}
                << QVariantMap{{"urgency", QVariant::fromValue(quint8(2))}} << 0;
        const QDBusReply<uint> reply = bus_.call(request);
        if (verified)
            QVERIFY(reply.isValid() && reply.value());
        else
            QCOMPARE(reply.error().name(), "org.freedesktop.DBus.Error.AccessDenied");
    }

    void shellRulesRemainStrict()
    {
        using namespace HyprShelld;
        daemon_.start(program_, {"--shell"});
        QVERIFY(daemon_.waitForStarted(3000));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(BannerProtocol::shellServer).value());
        const auto send = [&](QVariantList args) {
            auto notice = mailNotice(BannerProtocol::shellServer);
            notice.setArguments(args);
            return bus_.call(notice);
        };
        const auto original = mailNotice(BannerProtocol::shellServer).arguments();
        for (const QStringList &invalid : QList<QStringList>{
                {"key"}, {"duplicate", "One", "duplicate", "Two"}, {"blank", "  "},
                {"key", "misleading\nlabel"}, {QString(129, 'k'), "Open"}, {"key", QString(65, 'l')},
                {"a", "Open", "b", "Mark read", "c", "Archive", "d", "One more"}}) {
            auto args = original;
            args[5] = invalid;
            QCOMPARE(send(args).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        }
        auto args = original;
        args[1] = 2593u;
        QCOMPARE(send(args).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        args[1] = 0u;
        args[7] = -2;
        QCOMPARE(send(args).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        args[7] = 0;
        args[3] = QString(32769, u'x');
        QCOMPARE(send(args).errorName(), "org.freedesktop.DBus.Error.LimitsExceeded");
    }

    void ordinaryContentAndActions()
    {
        using namespace HyprShelld;
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        const auto key = QString(4096, u'k');
        auto args = mailNotice(service).arguments();
        args[0] = QStringLiteral("Test\u202eApp\t");
        args[3] = QStringLiteral("<b>Visible</b>\u2069") + QString(40000, u'x');
        args[4] = QStringLiteral("Body\u0001") + QString(60000, u'y');
        args[5] = QStringList{"", "skip", key, QString(256, u'z'), key, "duplicate", "a", "First\tlabel",
                              "b", "Second", "c", "Third", "default", "", "odd"};
        args[7] = -9;
        const QDBusReply<uint> delivered = call("Notify", args);
        QVERIFY(delivered.isValid());
        QTRY_COMPARE(renderer.notificationId(), delivered.value());
        QVERIFY(renderer.summary().startsWith("<b>Visible</b>") && renderer.summary().size() <= 512);
        QVERIFY(renderer.body().startsWith("Body") && renderer.body().size() <= 4096);
        QVERIFY(!renderer.appName().contains(u'\u202e') && !renderer.appName().contains(u'\t'));
        QVERIFY(!renderer.summary().contains(u'\u2069') && !renderer.body().contains(u'\x01'));
        QCOMPARE(renderer.actionLabels().size(), 3);
        QVERIFY(renderer.actionLabels().contains(QStringLiteral("Open")));
        for (const auto &label : renderer.actionLabels())
            QVERIFY(!label.isEmpty() && label.size() <= 64 && !label.contains(u'\t'));
        renderer.invokeAction(renderer.actionToken(), 0);
        QTRY_COMPARE(events_.invoked.size(), 1);
        QCOMPARE(events_.invoked.first().second, key);
        args[5] = QStringList{"default", ""};
        const QDBusReply<uint> actionable = call("Notify", args);
        QTRY_COMPARE(renderer.notificationId(), actionable.value());
        QCOMPARE(renderer.actionLabels(), QStringList{"Open"});
        renderer.invokeAction(renderer.actionToken(), 0);
        QTRY_COMPARE(events_.invoked.size(), 2);
        QCOMPARE(events_.invoked.last().second, "default");
        const QDBusReply<uint> dismissible = bus_.call(mailNotice(service));
        QTRY_COMPARE(renderer.notificationId(), dismissible.value());
        renderer.dismissBanner(renderer.actionToken());
        QTRY_COMPARE(renderer.activeCount(), 0);
        QCOMPARE(events_.invoked.size(), 2);
    }

    void applicationNamesDoNotSelectShellArtwork()
    {
        using namespace HyprShelld;
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        for (const QString &label : QStringList{"Files", "Emaild"}) {
            auto args = mailNotice(service).arguments();
            args[0] = label;
            const QDBusReply<uint> delivered = call("Notify", args);
            QVERIFY(delivered.isValid());
            QTRY_COMPARE(renderer.notificationId(), delivered.value());
            QCOMPARE(renderer.appName(), label + " (app)");
            QCOMPARE(field(&renderer, 0, "entryAppName").toString(), renderer.appName());
        }
    }

    void unrelatedNoticesDoNotInterruptSenderWatch()
    {
        using namespace HyprShelld;
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());

        // Check for a gap directly on this test's private broker. Timing
        // a sender exit between two watch updates would make this flaky.
        QProcess monitor;
        const auto name = QUuid::createUuid().toString();
        const auto cleanup = qScopeGuard([&] {
            stop(monitor);
            QDBusConnection::disconnectFromBus(name);
        });
        monitor.start("dbus-monitor", {"--address", address_,
            "type='method_call',interface='org.freedesktop.DBus',member='RemoveMatch'"});
        QVERIFY(monitor.waitForReadyRead(2000));
        QByteArray rules;
        {
            auto other = QDBusConnection::connectToBus(address_, name);
            QVERIFY(other.isConnected());
            const QDBusReply<uint> kept = other.call(mailNotice(service));
            QVERIFY(kept.isValid());
            QTRY_COMPARE(renderer.notificationId(), kept.value());
            QVERIFY(!renderer.actionLabels().isEmpty());
            const QDBusReply<uint> temporary = bus_.call(mailNotice(service));
            QVERIFY(temporary.isValid());
            QCOMPARE(call("CloseNotification", {temporary.value()}).type(), QDBusMessage::ReplyMessage);
            QTRY_COMPARE(renderer.activeCount(), 1);
            QTRY_VERIFY_WITH_TIMEOUT((rules += monitor.readAllStandardOutput()).contains(
                "arg0='" + bus_.baseService().toUtf8() + "'"), 1500);
            QVERIFY(!rules.contains("arg0='" + other.baseService().toUtf8() + "'"));
        }
        QDBusConnection::disconnectFromBus(name);
        QTRY_VERIFY(field(&renderer, 0, "entryActionLabels").toStringList().isEmpty());
        QCOMPARE(field(&renderer, 0, "entrySummary").toString(), "Three new messages");
    }

    void appExitBeforeReplyLeavesOnlyTheText()
    {
        using namespace HyprShelld;
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        QProcess sender;
        sender.setProcessEnvironment(environment_);
        sender.start("busctl", {"--address=" + address_, "--expect-reply=no", "call", service, path,
                               service, "Notify", "susssasa{sv}i", "Synthetic", "2593", "", "Posted",
                               "Body", "2", "key", "Open", "0", "0"});
        QVERIFY2(sender.waitForFinished(3000), sender.readAllStandardError().constData());
        QCOMPARE(sender.exitCode(), 0);
        QTRY_COMPARE(renderer.notificationId(), 2593u);
        QTRY_VERIFY_WITH_TIMEOUT(renderer.actionLabels().isEmpty(), 1500);
        QCOMPARE(renderer.summary(), "Posted");
        QCOMPARE(renderer.activeCount(), 1);
        QCOMPARE(notify(2593, "Replaced", 0).value(), 2593u);
    }

    void shellModePreservesDesktopProvider()
    {
        using namespace HyprShelld;
        const auto incumbent = bus_.interface()->registerService(service,
            QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::AllowReplacement);
        QVERIFY(incumbent.isValid());
        QCOMPARE(incumbent.value(), QDBusConnectionInterface::ServiceRegistered);
        daemon_.start(program_, {"--shell"});
        QVERIFY(daemon_.waitForStarted(3000));
        qputenv("HYPRSHELLD_TEST_NOTIFICATION_PID", QByteArray::number(daemon_.processId()));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(BannerProtocol::shellServer).value());
        QCOMPARE(bus_.interface()->serviceOwner(service).value(), bus_.baseService());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        const QDBusReply<uint> delivered = bus_.call(mailNotice(BannerProtocol::shellServer));
        QVERIFY(delivered.isValid());
        QTRY_COMPARE(renderer.notificationId(), delivered.value());
        QCOMPARE(renderer.actionLabels().size(), 3);
        QCOMPARE(bus_.interface()->serviceOwner(service).value(), bus_.baseService());

        NotificationReceiverInfo info;
        QCOMPARE(info.provider(), NotificationReceiverInfo::Other);
        QVERIFY(bus_.unregisterService(service));
        QTRY_COMPARE(info.provider(), NotificationReceiverInfo::Unavailable);
        QTest::qWait(1000);
        QVERIFY(bus_.registerService(service));
        QTRY_COMPARE(info.provider(), NotificationReceiverInfo::Other);
        QVERIFY(bus_.unregisterService(service));
        QTRY_COMPARE(info.provider(), NotificationReceiverInfo::Unavailable);
        QTest::qWait(4510); // The first five-second deadline must no longer apply.
        QVERIFY(!bus_.interface()->isServiceRegistered(service).value());
        QTRY_COMPARE_WITH_TIMEOUT(info.provider(), NotificationReceiverInfo::Shell, 3000);
        const auto desktop = bus_.interface()->serviceOwner(service).value();
        QVERIFY(!desktop.isEmpty());
        QVERIFY(desktop != bus_.interface()->serviceOwner(BannerProtocol::shellServer).value());
        QVERIFY(!bus_.registerService(service));
        using Interface = QDBusConnectionInterface;
        const auto replacement = bus_.interface()->registerService(service, Interface::ReplaceExistingService);
        QVERIFY(replacement.isValid());
        QVERIFY(replacement.value() != Interface::ServiceRegistered);
        QCOMPARE(bus_.interface()->serviceOwner(service).value(), desktop);
        auto untrusted = QDBusMessage::createMethodCall(service, BannerProtocol::controlPath,
                                                        BannerProtocol::control, BannerProtocol::dismiss);
        untrusted << delivered.value();
        QCOMPARE(bus_.call(untrusted).type(), QDBusMessage::ErrorMessage);
        QProcess client;
        client.setProcessEnvironment(environment_);
        client.start("notify-send", {"--print-id", "--expire-time=0", "--action=key=Explore", "Public card"});
        QVERIFY(client.waitForReadyRead(4000));
        const auto id = client.readLine().trimmed().toUInt();
        QVERIFY(id);
        QTRY_COMPARE(renderer.notificationId(), id);
        QCOMPARE(renderer.summary(), "Public card");
        QTRY_COMPARE(renderer.actionLabels(), QStringList{"Explore"});
        renderer.invokeAction(renderer.actionToken(), 0);
        QVERIFY(client.waitForFinished(4000));
        QCOMPARE(client.exitCode(), 0);
        QCOMPARE(client.readAllStandardOutput().trimmed(), "key");
        QCOMPARE(events_.invoked.size(), 0);
        QTRY_VERIFY(events_.closed.contains(std::make_pair(id, 2u)));
        QTRY_COMPARE(renderer.activeCount(), 1);
    }

    void emptyOverrideUsesDesktop()
    {
        auto env = environment_;
        env.insert("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", QStringLiteral(""));
        daemon_.setProcessEnvironment(env);
        daemon_.start(program_, {"--shell"});
        QVERIFY(daemon_.waitForStarted(3000));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(HyprShelld::BannerProtocol::shellServer).value());
        QTRY_VERIFY_WITH_TIMEOUT(bus_.interface()->isServiceRegistered(service).value(), 1500);
        QVERIFY(notify(0, "Delivered", 0).isValid());
    }

    void alternateBusDoesNotTakeDesktopName()
    {
        using namespace HyprShelld;
        auto env = environment_;
        env.insert("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_);
        daemon_.setProcessEnvironment(env);
        daemon_.start(program_, {"--shell"});
        QVERIFY(daemon_.waitForStarted(3000));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(BannerProtocol::shellServer).value());
        QVERIFY(QDBusReply<uint>(bus_.call(mailNotice(BannerProtocol::shellServer))).isValid());
        QVERIFY(!bus_.interface()->isServiceRegistered(service).value());
    }

    void doesNotDisplaceActivatableProvider()
    {
        using namespace HyprShelld;
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QFile descriptor(temp.filePath(service + ".service"));
        QVERIFY(descriptor.open(QIODevice::WriteOnly));
        QVERIFY(descriptor.write("[D-BUS Service]\nName=org.freedesktop.Notifications\nExec=/usr/bin/false\n") > 0);
        descriptor.close();
        QFile config(qEnvironmentVariable("HYPRSHELLD_TEST_BUS_CONFIG"));
        QVERIFY(config.open(QIODevice::ReadOnly));
        auto cfg = config.readAll();
        // Model brokers that update their service list without a signal.
        cfg.replace("</policy>", "<deny receive_interface='org.freedesktop.DBus' "
                                  "receive_member='ActivatableServicesChanged'/></policy>");
        cfg.replace("</busconfig>", "<servicedir>" + temp.path().toUtf8() + "</servicedir></busconfig>");
        QFile local(temp.filePath("bus.conf"));
        QVERIFY(local.open(QIODevice::WriteOnly));
        QCOMPARE(local.write(cfg), cfg.size());
        local.close();
        QProcess broker;
        const auto cleanup = qScopeGuard([&] {
            stop(daemon_);
            QDBusConnection::disconnectFromBus("activatable-only");
            stop(broker);
        });
        broker.start("dbus-daemon", {"--nofork", "--print-address=1", "--config-file=" + local.fileName()});
        QVERIFY2(broker.waitForReadyRead(2000), broker.readAllStandardError().constData());
        const auto address = broker.readLine().trimmed();
        QVERIFY(address.startsWith("unix:"));
        auto bus = QDBusConnection::connectToBus(QString::fromUtf8(address), "activatable-only");
        QVERIFY(bus.isConnected());
        QVERIFY(bus.interface()->activatableServiceNames().value().contains(service));
        auto env = environment_;
        env.insert("DBUS_SESSION_BUS_ADDRESS", QString::fromUtf8(address));
        daemon_.setProcessEnvironment(env);
        daemon_.start(program_, {"--shell"});
        QVERIFY(daemon_.waitForStarted(3000));
        QTRY_VERIFY(bus.interface()->isServiceRegistered(BannerProtocol::shellServer).value());
        QVERIFY(QDBusReply<uint>(bus.call(mailNotice(BannerProtocol::shellServer))).isValid());
        QVERIFY(!bus.interface()->isServiceRegistered(service).value());
        QTest::qWait(650); // More than one fixture recheck interval.
        QVERIFY(!bus.interface()->isServiceRegistered(service).value());
        QVERIFY(descriptor.remove());
        QTRY_VERIFY_WITH_TIMEOUT(!bus.interface()->activatableServiceNames().value().contains(service), 2500);
        QTRY_VERIFY_WITH_TIMEOUT(bus.interface()->isServiceRegistered(service).value(), 1800);
        QVERIFY(QDBusReply<uint>(bus.call(mailNotice(service))).isValid());
    }

    void shellLockPreviewRequiresConsentAndOmitsActions()
    {
        using namespace HyprShelld;
        QVERIFY(config_.publish(bus_));
        auto environment = environment_;
        environment.insert("HYPRSHELLD_TEST_CONFIG_PID", QString::number(QCoreApplication::applicationPid()));
        environment.insert("HYPRSHELLD_TEST_LOCK_PID", QString::number(QCoreApplication::applicationPid()));
        daemon_.setProcessEnvironment(environment);
        daemon_.start(program_, {"--shell-only"});
        daemon_.setProcessEnvironment(environment_);
        QVERIFY(daemon_.waitForStarted(3000));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(BannerProtocol::shellServer).value());
        const QDBusReply<uint> delivered = bus_.call(mailNotice(BannerProtocol::shellServer));
        QVERIFY(delivered.isValid());
        const auto request = QDBusMessage::createMethodCall(BannerProtocol::shellServer, BannerProtocol::controlPath,
                                                             BannerProtocol::control, BannerProtocol::lockPreview);
        const auto preview = [&]() -> QStringList {
            const QDBusPendingReply<QStringList> reply = bus_.asyncCall(request, 1000);
            if (!QTest::qWaitFor([&] { return reply.isFinished(); }, 1500) || reply.isError())
                return {QStringLiteral("ERROR")};
            return reply.value();
        };
        QVERIFY(preview().isEmpty());
        config_.hidden = false;
        const QStringList expected{"1", "Emaild", "Three new messages", "Private subject"};
        QCOMPARE(preview(), expected);
        config_.hidden = true;
        QVERIFY(preview().isEmpty());
        QVERIFY(events_.invoked.isEmpty());
    }

    void installedDaemonRejectsImpersonation()
    {
        using namespace HyprShelld;
        daemon_.start(qEnvironmentVariable("HYPRSHELLD_INSTALLED_NOTIFICATIOND"), {"--shell"});
        QVERIFY(daemon_.waitForStarted(3000));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(BannerProtocol::shellServer).value());
        QCOMPARE(bus_.call(mailNotice(BannerProtocol::shellServer)).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(service).value());
        QVERIFY(QDBusReply<uint>(bus_.call(mailNotice(service))).isValid());
        auto preview = QDBusMessage::createMethodCall(BannerProtocol::shellServer, BannerProtocol::controlPath,
                                                      BannerProtocol::control, BannerProtocol::lockPreview);
        QCOMPARE(bus_.call(preview).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
        QVERIFY(bus_.registerService(BannerProtocol::renderer));
        auto snapshot = QDBusMessage::createMethodCall(BannerProtocol::shellServer, BannerProtocol::controlPath,
                                                       BannerProtocol::control, BannerProtocol::requestSnapshot);
        snapshot << QUuid::createUuid().toString(QUuid::WithoutBraces);
        QCOMPARE(bus_.call(snapshot).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
    }

    void routinePresentationDeadlines()
    {
        using namespace std::chrono_literals;
        HyprShelld::NotificationBannerClient renderer;
        renderer.update(17, "App", "Saving", {});
        QCOMPARE(renderer.expiry_.interval(), 15000);
        QVERIFY(renderer.expiry_.isActive());
        const auto original = renderer.expiry_.id();
        renderer.update(17, "App", "Saving", {});
        QCOMPARE(renderer.expiry_.id(), original);

        // Advance the original presentation age without a minute of sleeps.
        renderer.opened_ -= 58s;
        renderer.update(17, "App", "Almost done", {});
        QCOMPARE(renderer.notificationId(), 17u);
        QVERIFY(renderer.expiry_.isActive());
        QVERIFY(renderer.expiry_.interval() > 0 && renderer.expiry_.interval() <= 2000);
        renderer.opened_ -= 3s;
        renderer.update(17, "App", "Saved", {});
        QCOMPARE(renderer.notificationId(), 0u);
        QVERIFY(!renderer.expiry_.isActive());
    }

    void bannerDeadlineOnlyWithdrawsThePresentation()
    {
        using namespace HyprShelld;
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        const auto id = notify(0, "Saving", 0).value();
        QVERIFY(id);
        QTRY_COMPARE(renderer.notificationId(), id);
        const auto firstVersion = renderer.property("bannerVersion").toString();
        QVERIFY(!firstVersion.isEmpty());
        QCOMPARE(notify(id, "Saved", 0).value(), id);
        QTRY_COMPARE(renderer.summary(), "Saved");
        QVERIFY(renderer.property("bannerVersion").toString() != firstVersion);
        renderer.dismissBanner(firstVersion);
        QTRY_COMPARE_WITH_TIMEOUT(renderer.notificationId(), 0u, 17500);
        QCOMPARE(renderer.activeCount(), 1);
        QCOMPARE(notify(id, "New text", 0).value(), id);
        QTRY_COMPARE(field(&renderer, 0, "entrySummary").toString(), "New text");
        QCOMPARE(renderer.notificationId(), 0u);
        const auto critical = notify(0, "Power", 0, {{"urgency", QVariant::fromValue<uchar>(2)}}).value();
        QTRY_COMPARE(renderer.notificationId(), critical);
        QVERIFY(renderer.property("critical").toBool());
        renderer.dismissBanner(renderer.property("bannerVersion").toString());
        QTRY_COMPARE(renderer.notificationId(), 0u);
        QCOMPARE(renderer.activeCount(), 1);
    }

    void bannerVersionsAndPriority()
    {
        using namespace HyprShelld;
        QVERIFY(startServer());
        CloseEvents renderer;
        QVERIFY(bus_.connect(service, BannerProtocol::path, BannerProtocol::renderer,
                             QStringLiteral("BannerDelivery"), &renderer, SLOT(delivery(uint,QString,bool,bool))));
        QVERIFY(bus_.connect(service, BannerProtocol::path, BannerProtocol::renderer,
                             BannerProtocol::changed, &renderer, SLOT(observeBanner(uint,QString,QString,QString))));
        QVERIFY(bus_.registerService(BannerProtocol::renderer));
        auto control = [&](const QString &method, const QVariantList &args) {
            auto message = QDBusMessage::createMethodCall(service, BannerProtocol::controlPath,
                                                         BannerProtocol::control, method);
            message.setArguments(args);
            return bus_.call(message).type();
        };
        QCOMPARE(control(BannerProtocol::requestSnapshot, {QUuid::createUuid().toString(QUuid::WithoutBraces)}),
                 QDBusMessage::ReplyMessage);
        const QVariantMap critical{{"urgency", QVariant::fromValue(quint8(2))}};
        const auto first = notify(0, "First", 0, critical);
        QVERIFY(first.isValid());
        QTRY_COMPARE(renderer.presentationMessages, 1);
        QCOMPARE(renderer.deliveries.size(), 1);
        const auto old = renderer.deliveries.first();
        QVERIFY(!old.version.isEmpty() && old.critical && old.fresh && old.id == first.value());
        const auto quiet = notify(0, "Wait", 0);
        QVERIFY(quiet.isValid());
        const auto second = notify(0, "Second", 0, critical);
        QVERIFY(second.isValid());
        QCOMPARE(notify(first.value(), "Old alarm update", 0, critical).value(), first.value());
        QCOMPARE(notify(second.value(), "Now routine", 0).value(), second.value());
        QTRY_VERIFY(renderer.presentationMessages >= 3);
        QCOMPARE(renderer.presentationMessages, 3);
        QCOMPARE(renderer.deliveries.size(), 3);
        const auto pressed = renderer.deliveries.at(1);
        const auto current = renderer.deliveries.last();
        QVERIFY(pressed.fresh && pressed.critical && pressed.id == second.value());
        QVERIFY(!current.fresh && !current.critical && current.id == second.value());
        QVERIFY(pressed.version != current.version);
        QCOMPARE(control("DismissVersion", {pressed.id, pressed.version}), QDBusMessage::ErrorMessage);
        QCOMPARE(control("DismissVersion", {current.id, current.version}), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(events_.closed.size(), 1);
        QCOMPARE(events_.closed.first(), std::make_pair(second.value(), 2U));
        const auto hidden = notify(0, "Hidden", 0, critical);
        QTRY_COMPARE(renderer.deliveries.size(), 4);
        QCOMPARE(control("ReleaseBanner", {hidden.value(), renderer.deliveries.last().version}),
                 QDBusMessage::ReplyMessage);
        QVERIFY(notify(hidden.value(), "Updated", 0, critical).isValid());
        const auto next = notify(0, "After release", 0);
        QTRY_COMPARE(renderer.deliveries.size(), 5);
        QCOMPARE(renderer.deliveries.last().id, next.value());
        QCOMPARE(events_.closed.size(), 1);
    }

    void rendererTracksCurrentBanner()
    {
        using namespace HyprShelld;
        QVERIFY(startServer());
        const auto first = notify(0, "Before Bard", 0);
        QVERIFY(first.isValid());
        {
            NotificationBannerClient disabled;
            disabled.setEnabled(true);
            QVERIFY(!bus_.interface()->isServiceRegistered(BannerProtocol::renderer).value());
        }

        // An ordinary subscribed bus peer must not receive banner content.
        QVERIFY(bus_.connect(service, BannerProtocol::path, BannerProtocol::renderer,
                             BannerProtocol::changed, &events_, SLOT(observeBanner(uint,QString,QString,QString))));
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        {
            NotificationBannerClient renderer;
            QVERIFY(!renderer.enabled());
            QVERIFY(!bus_.interface()->isServiceRegistered(BannerProtocol::renderer).value());
            QVERIFY(QDBusReply<QStringList>(call("GetCapabilities")).value().contains("body"));
            renderer.setEnabled(true);
            QTRY_VERIFY(renderer.available());
            QCOMPARE(renderer.activeCount(), 1);
            QCOMPARE(renderer.notificationId(), 0U);
            QVERIFY(renderer.summary().isEmpty() && renderer.body().isEmpty());
            const QDBusReply<QStringList> capabilities = call("GetCapabilities");
            QVERIFY(capabilities.isValid());
            QVERIFY(capabilities.value().contains("body"));
            const QDBusReply<uint> replacement = call("Notify", {
                QStringLiteral("Changed app"), first.value(), QString(), QStringLiteral("<b>Plain text</b>"),
                QStringLiteral("Replacement body"), QStringList(), QVariantMap(), 0});
            QVERIFY(replacement.isValid());
            // Updating a center row that predates the renderer must never reopen its banner.
            QTRY_COMPARE(field(&renderer, 0, "entrySummary").toString(), QStringLiteral("<b>Plain text</b>"));
            QCOMPARE(field(&renderer, 0, "entryAppName").toString(), QStringLiteral("Changed app"));
            QCOMPARE(field(&renderer, 0, "entryBody").toString(), QStringLiteral("Replacement body"));
            QCOMPARE(renderer.notificationId(), 0U);

            bool acceptedForgedBanner = false;
            connect(&renderer, &NotificationBannerClient::changed, this, [&] {
                if (renderer.notificationId() == 999U)
                    acceptedForgedBanner = true;
            });
            auto forged = QDBusMessage::createTargetedSignal(BannerProtocol::renderer, BannerProtocol::path,
                                                             BannerProtocol::renderer, BannerProtocol::changed);
            forged << 999U << QString() << QStringLiteral("Forged") << QString();
            QVERIFY(bus_.send(forged));
            const auto second = notify(0, "Second", 0);
            QVERIFY(second.isValid());
            QTRY_COMPARE(renderer.notificationId(), second.value());
            QCOMPARE(call("CloseNotification", {first.value()}).type(), QDBusMessage::ReplyMessage);
            QTRY_COMPARE(events_.closed.size(), 1);
            QCOMPARE(renderer.notificationId(), second.value());
            QCOMPARE(renderer.summary(), QStringLiteral("Second"));
            QVERIFY(!acceptedForgedBanner);
        }
        NotificationBannerClient restarted;
        restarted.setEnabled(true);
        QTRY_VERIFY(restarted.available());
        QCOMPARE(restarted.activeCount(), 1);
        QCOMPARE(restarted.notificationId(), 0U);
        restarted.setEnabled(false);
        QCOMPARE(restarted.notificationId(), 0U);
        QVERIFY(restarted.summary().isEmpty());
        QVERIFY(!bus_.interface()->isServiceRegistered(BannerProtocol::renderer).value());
        QTRY_VERIFY(QDBusReply<QStringList>(call("GetCapabilities")).value().contains("body"));
        const auto hidden = notify(0, "While disabled", 0);
        QVERIFY(hidden.isValid());
        QCOMPARE(restarted.notificationId(), 0U);
        restarted.setEnabled(true);
        QTRY_VERIFY(restarted.available());
        QCOMPARE(restarted.activeCount(), 2);
        QCOMPARE(restarted.notificationId(), 0U);
        const auto expiring = notify(hidden.value(), "Expires", 150);
        QVERIFY(expiring.isValid());
        QTRY_COMPARE(restarted.activeCount(), 1);
        QCOMPARE(restarted.notificationId(), 0U);
        QVERIFY(restarted.body().isEmpty());
        QCOMPARE(events_.presentationMessages, 0);
    }

    void rendererDiscardsPriorSubscriptionAtUnlock()
    {
        using namespace HyprShelld;
        config_.enabled = true;
        QVERIFY(config_.publish(bus_));
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available() && renderer.historyEnabled());

        // The blocking Notify returns before our event loop dispatches its row and banner.
        const auto queued = notify(0, "Queued before lock", 0);
        QVERIFY(queued.isValid());
        QCOMPARE(renderer.activeCount(), 0);
        renderer.setEnabled(false);
        QVERIFY(!renderer.available() && !renderer.historyEnabled());
        QCOMPARE(renderer.activeCount(), 0);
        QCOMPARE(renderer.historyCount(), 0);
        QCOMPARE(renderer.notificationId(), 0U);
        QVERIFY(renderer.appName().isEmpty() && renderer.summary().isEmpty() && renderer.body().isEmpty());
        const auto active = notify(0, "Locked active", 0);
        const auto expired = notify(0, "Locked expiry", 45);
        QVERIFY(active.isValid() && expired.isValid());

        QTRY_VERIFY(events_.closed.contains(std::make_pair(expired.value(), 1U)));
        QCOMPARE(renderer.activeCount(), 0);
        QCOMPARE(renderer.historyCount(), 0);
        QList<quint32> presentations;
        connect(&renderer, &NotificationBannerClient::changed, this, [&] {
            if (renderer.notificationId())
                presentations.append(renderer.notificationId());
        });
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        QCOMPARE(renderer.activeCount(), 2);
        QCOMPARE(field(&renderer, 0, "entryId").toUInt(), active.value());
        QCOMPARE(renderer.historyCount(), 1);
        QCOMPARE(field(renderer.historyEntries(), 0, "entryId").toUInt(), expired.value());
        QCOMPARE(renderer.notificationId(), 0U);

        // Do not pump the event loop between lock transitions. Old live updates and an
        // entire abandoned snapshot may still be queued when the final subscription begins.
        QVERIFY(notify(queued.value(), "Delayed live before relock", 0).isValid());
        renderer.setEnabled(false);
        renderer.setEnabled(true);
        QVERIFY(notify(queued.value(), "Delayed live after abandoned snapshot", 0).isValid());
        renderer.setEnabled(false);
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        QCOMPARE(field(&renderer, 1, "entrySummary").toString(), QStringLiteral("Delayed live after abandoned snapshot"));
        QCOMPARE(renderer.activeCount(), 2);
        QCOMPARE(renderer.historyCount(), 1);
        QCOMPARE(renderer.notificationId(), 0U);
        QVERIFY(presentations.isEmpty());

        const auto live = notify(0, "Fresh after unlock", 0);
        QVERIFY(live.isValid());
        QTRY_COMPARE(renderer.notificationId(), live.value());
        QCOMPARE(presentations, QList<quint32>{live.value()});
    }

    void focusSuppressesOnlyRoutineBanners()
    {
        using namespace HyprShelld;
        auto env = environment_;
        env.insert("HYPRSHELLD_TEST_CLOCK_PID", QString::number(QCoreApplication::applicationPid()));
        daemon_.setProcessEnvironment(env);
        config_.enabled = true;
        QVERIFY(config_.publish(bus_));
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available() && renderer.historyEnabled());
        const auto initial = notify(0, "Before focus", 0);
        QVERIFY(initial.isValid());
        QTRY_COMPARE(renderer.notificationId(), initial.value());

        FocusClock clock(address_);
        QVERIFY(clock.publish());
        QTRY_COMPARE(renderer.notificationId(), 0U);
        QCOMPARE(renderer.activeCount(), 1);
        QCOMPARE(clock.requests.size(), 1);
        QCOMPARE(clock.requests.first(), Clock::encode({{"action", "quiet"}}));
        QList<quint32> shown;
        connect(&renderer, &NotificationBannerClient::changed, this, [&] {
            if (renderer.notificationId())
                shown.append(renderer.notificationId());
        });
        const auto silent = notify(0, "Keep in history", 100);
        QVERIFY(silent.isValid());
        QTRY_COMPARE(renderer.historyCount(), 1);
        QCOMPARE(renderer.notificationId(), 0U);
        const auto routine = notify(0, "Keep in center", 0, {{"urgency", QVariant::fromValue(quint8(1))}});
        QVERIFY(routine.isValid());
        QTRY_COMPARE(renderer.activeCount(), 2);
        QCOMPARE(field(&renderer, 0, "entryId").toUInt(), routine.value());
        QVERIFY(shown.isEmpty());

        const auto critical = notify(0, "Critical", 0, {{"urgency", QVariant::fromValue(quint8(2))}});
        QVERIFY(critical.isValid());
        QTRY_COMPARE(renderer.notificationId(), critical.value());
        QVERIFY(notify(routine.value(), "Quiet replacement", 0).isValid());
        QTRY_COMPARE(field(&renderer, 1, "entrySummary").toString(), "Quiet replacement");
        QCOMPARE(renderer.notificationId(), critical.value());
        QVERIFY(notify(critical.value(), "Downgraded", 0).isValid());
        QTRY_COMPARE(renderer.notificationId(), 0U);

        auto wake = QDBusMessage::createMethodCall(service, path, service, "Notify");
        wake << QStringLiteral("Clock") << 0u << QString() << QStringLiteral("Alarm")
             << QString() << QStringList() << QVariantMap() << 0;
        const QDBusReply<uint> alarm = clock.bus.call(wake, QDBus::Block, 1000);
        QVERIFY(alarm.isValid());
        QTRY_COMPARE(renderer.notificationId(), alarm.value());
        clock.response = Clock::encode({{"quiet", false}});
        emit clock.Changed();
        QTRY_COMPARE(clock.requests.size(), 2);
        const auto after = notify(0, "After focus", 0);
        QVERIFY(after.isValid());
        QTRY_COMPARE(renderer.notificationId(), after.value());
        QVERIFY(!shown.contains(routine.value()) && !shown.contains(silent.value()));
        QCOMPARE(renderer.historyCount(), 1);
    }

    void focusLostOwnerAndInvalidReplyRestoreBanners()
    {
        using namespace HyprShelld;
        auto env = environment_;
        env.insert("HYPRSHELLD_TEST_CLOCK_PID", QString::number(QCoreApplication::applicationPid()));
        daemon_.setProcessEnvironment(env);
        FocusClock clock(address_);
        QVERIFY(clock.publish());
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available() && !clock.requests.isEmpty());
        QVERIFY(notify(0, "Quiet from startup", 0).isValid());
        QTRY_COMPARE(renderer.activeCount(), 1);
        QCOMPARE(renderer.notificationId(), 0U);

        const auto reads = clock.requests.size();
        clock.response = Clock::encode({{"quiet", "true"}});
        emit clock.Changed();
        QTRY_VERIFY(clock.requests.size() > reads);
        const auto invalid = notify(0, "Invalid flag", 0);
        QVERIFY(invalid.isValid());
        QTRY_COMPARE(renderer.notificationId(), invalid.value());
        clock.response = Clock::encode({{"quiet", true}});
        emit clock.Changed();
        QTRY_COMPARE(renderer.notificationId(), 0U);
        QVERIFY(clock.bus.unregisterService(Clock::busName));
        const auto lost = notify(0, "Clock unavailable", 0);
        QVERIFY(lost.isValid());
        QTRY_COMPARE(renderer.notificationId(), lost.value());
    }

    void untrustedClockCannotHideBanners()
    {
        using namespace HyprShelld;
        FocusClock clock(address_);
        QVERIFY(clock.publish());
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        emit clock.Changed();
        const auto ordinary = notify(0, "Ordinary message", 0);
        QVERIFY(ordinary.isValid());
        QTRY_COMPARE(renderer.notificationId(), ordinary.value());
        QVERIFY(clock.requests.isEmpty());
    }

    void activeCenterTracksLifecycle()
    {
        using namespace HyprShelld;
        QVERIFY(startServer());
        // Even late-joining renderers see only records that are still active.
        const auto retired = notify(0, "Retired", 0);
        QVERIFY(retired.isValid());
        QCOMPARE(call("CloseNotification", {retired.value()}).type(), QDBusMessage::ReplyMessage);
        const auto first = notify(0, "Older item", 0);
        const auto second = notify(0, "Latest arrival", 0);
        QVERIFY(first.isValid() && second.isValid());
        QVERIFY(notify(first.value(), "Updated older item", 0).isValid());

        QVERIFY(bus_.connect(service, BannerProtocol::path, BannerProtocol::renderer, BannerProtocol::itemChanged,
                             &events_, SLOT(observeBanner(uint,QString,QString,QString))));
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        QCOMPARE(renderer.activeCount(), 2);
        const auto roles = renderer.roleNames();
        const auto field = [&](int row, const char *name) {
            return renderer.data(renderer.index(row), roles.key(name));
        };
        QCOMPARE(field(0, "entryId").toUInt(), second.value());
        QCOMPARE(field(1, "entryId").toUInt(), first.value());
        QCOMPARE(field(1, "entrySummary").toString(), QStringLiteral("Updated older item"));
        const auto key = field(1, "entryKey").toString();
        QVERIFY(!key.isEmpty());
        const QPersistentModelIndex originalRow(renderer.index(1));
        const QDBusReply<uint> replaced = call("Notify", {QStringLiteral("Updated app"), first.value(), QString(),
            QStringLiteral("New title"), QStringLiteral("<b>literal body</b>"), QStringList(), QVariantMap(), 0});
        QVERIFY(replaced.isValid());
        QTRY_COMPARE(field(1, "entrySummary").toString(), QStringLiteral("New title"));
        QCOMPARE(field(1, "entryBody").toString(), QStringLiteral("<b>literal body</b>"));
        QCOMPARE(field(1, "entryAppName").toString(), QStringLiteral("Updated app"));
        QCOMPARE(field(1, "entryKey").toString(), key);
        QCOMPARE(originalRow.row(), 1);
        QCOMPARE(renderer.activeCount(), 2);

        auto unprivileged = QDBusMessage::createMethodCall(service, BannerProtocol::controlPath,
                                                           BannerProtocol::control, BannerProtocol::dismiss);
        unprivileged << first.value();
        const QDBusReply<void> refused = bus_.call(unprivileged);
        QCOMPARE(refused.error().type(), QDBusError::AccessDenied);
        auto snapshot = QDBusMessage::createMethodCall(service, BannerProtocol::controlPath,
                                                       BannerProtocol::control, BannerProtocol::requestSnapshot);
        snapshot << QUuid::createUuid().toString(QUuid::WithoutBraces);
        QCOMPARE(QDBusReply<void>(bus_.call(snapshot)).error().type(), QDBusError::AccessDenied);
        auto forged = QDBusMessage::createTargetedSignal(BannerProtocol::renderer, BannerProtocol::path,
                                                         BannerProtocol::renderer, BannerProtocol::itemRemoved);
        forged << second.value();
        QVERIFY(bus_.send(forged));

        renderer.dismissNotification(key);
        renderer.dismissNotification(key);
        QTRY_COMPARE(renderer.activeCount(), 1);
        QTRY_COMPARE(events_.closed.size(), 2);
        QCOMPARE(events_.closed.back(), std::make_pair(first.value(), 2U));
        QCOMPARE(field(0, "entryId").toUInt(), second.value());
        QVERIFY(!originalRow.isValid());
        const auto third = notify(0, "Expires", 250);
        QVERIFY(third.isValid());
        QTRY_COMPARE(renderer.activeCount(), 2);
        QCOMPARE(field(0, "entryId").toUInt(), third.value());
        QTRY_COMPARE(renderer.activeCount(), 1);
        QTRY_COMPARE(events_.closed.size(), 3);
        QCOMPARE(events_.closed.back(), std::make_pair(third.value(), 1U));
        QCOMPARE(call("CloseNotification", {second.value()}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(renderer.activeCount(), 0);
        QTRY_COMPARE(events_.closed.size(), 4);
        QCOMPARE(events_.closed.back(), std::make_pair(second.value(), 3U));
        QVERIFY(renderer.available());
        renderer.setEnabled(false);
        QVERIFY(!renderer.available());
        QCOMPARE(events_.presentationMessages, 0);
    }

    void historyRetainsOnlyEligibleExpiries()
    {
        using namespace HyprShelld;
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        QVERIFY(!renderer.historyEnabled());
        const auto preConsent = notify(0, "Already active", 3000);
        QVERIFY(preConsent.isValid());
        const auto hidden = notify(0, "Before consent", 50);
        QVERIFY(hidden.isValid());
        QTRY_COMPARE(events_.closed.size(), 1);
        QVERIFY(config_.publish(bus_));
        QVERIFY(config_.setEnabled(bus_, true));
        QTRY_VERIFY(renderer.historyEnabled());
        QCOMPARE(renderer.historyCount(), 0);
        QVERIFY(bus_.connect(service, BannerProtocol::path, BannerProtocol::renderer, BannerProtocol::historyAdded,
                             &events_, SLOT(observeBanner(uint,QString,QString,QString))));

        const auto replaced = notify(0, "Original", 0, {{"transient", true}});
        QVERIFY(replaced.isValid());
        QVERIFY(notify(replaced.value(), "Final body revision", 60, {{"transient", false}}).isValid());
        QTRY_COMPARE(renderer.historyCount(), 1);
        auto *history = renderer.historyEntries();
        QCOMPARE(field(history, 0, "entryId").toUInt(), replaced.value());
        QCOMPARE(field(history, 0, "entrySummary").toString(), QStringLiteral("Final body revision"));
        QCOMPARE(field(history, 0, "entryBody").toString(), QStringLiteral("Notification body"));

        const auto nowTransient = notify(0, "Becomes transient", 0);
        QVERIFY(nowTransient.isValid());
        QVERIFY(notify(nowTransient.value(), "Transient replacement", 60, {{"transient", true}}).isValid());
        QVERIFY(notify(0, "Malformed hint", 60, {{"transient", QStringLiteral("invalid")}}).isValid());
        const auto senderClosed = notify(0, "Sender closed", 0);
        QVERIFY(senderClosed.isValid());
        QCOMPARE(call("CloseNotification", {senderClosed.value()}).type(), QDBusMessage::ReplyMessage);
        const auto dismissed = notify(0, "Dismiss me", 0);
        QVERIFY(dismissed.isValid());
        QTRY_COMPARE(field(&renderer, 0, "entryId").toUInt(), dismissed.value());
        renderer.dismissNotification(field(&renderer, 0, "entryKey").toString());
        QTRY_VERIFY(events_.closed.contains(std::make_pair(dismissed.value(), 2U)));
        QTRY_VERIFY(events_.closed.contains(std::make_pair(nowTransient.value(), 1U)));
        QTRY_VERIFY(events_.closed.contains(std::make_pair(preConsent.value(), 1U)));
        QCOMPARE(renderer.historyCount(), 1);

        auto unprivileged = QDBusMessage::createMethodCall(service, BannerProtocol::controlPath,
                                                            BannerProtocol::control, BannerProtocol::clearHistory);
        const QDBusReply<void> denied = bus_.call(unprivileged);
        QCOMPARE(denied.error().type(), QDBusError::AccessDenied);
        auto forged = QDBusMessage::createTargetedSignal(BannerProtocol::renderer, BannerProtocol::path,
                                                         BannerProtocol::renderer, BannerProtocol::historyAdded);
        forged << 9999U << QStringLiteral("Fake") << QStringLiteral("Fake") << QStringLiteral("Fake");
        QVERIFY(bus_.send(forged));
        const auto surviving = notify(0, "Clear preserves active", 0);
        QVERIFY(surviving.isValid());
        QTRY_COMPARE(renderer.activeCount(), 1);
        QCOMPARE(renderer.historyCount(), 1);
        renderer.clearHistory();
        QTRY_COMPARE(renderer.historyCount(), 0);
        QCOMPARE(renderer.activeCount(), 1);
        QVERIFY(renderer.historyEnabled());
        QCOMPARE(events_.presentationMessages, 0);
    }

    void historyBoundAndRendererAbsence()
    {
        using namespace HyprShelld;
        config_.enabled = true;
        QVERIFY(config_.publish(bus_));
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available() && renderer.historyEnabled());
        renderer.setEnabled(false);
        const auto first = notify(0, "Evict first", 35);
        const auto second = notify(0, "Evict second", 35);
        QVERIFY(first.isValid() && second.isValid());
        QTRY_COMPARE(events_.closed.size(), 2);
        QSet<uint> expected;
        for (int i = 0; i < 49; ++i) {
            const auto next = notify(0, QString::number(i), 40);
            QVERIFY(next.isValid());
            expected.insert(next.value());
        }
        QTRY_COMPARE(events_.closed.size(), 51);
        const auto newest = notify(0, "Most recently expired", 30);
        QVERIFY(newest.isValid());
        expected.insert(newest.value());
        QTRY_COMPARE(events_.closed.size(), 52);
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        QCOMPARE(renderer.activeCount(), 0);
        QCOMPARE(renderer.historyCount(), 50);
        auto *history = renderer.historyEntries();
        QCOMPARE(field(history, 0, "entryId").toUInt(), newest.value());
        QSet<uint> actual;
        for (int row = 0; row < history->rowCount(); ++row)
            actual.insert(field(history, row, "entryId").toUInt());
        QCOMPARE(actual, expected);
        const auto oldest = field(history, 49, "entryId").toUInt();
        const auto liveExpiry = notify(0, "Added while visible", 30);
        QVERIFY(liveExpiry.isValid());
        QTRY_COMPARE(field(history, 0, "entryId").toUInt(), liveExpiry.value());
        QCOMPARE(renderer.historyCount(), 50);
        for (int row = 0; row < history->rowCount(); ++row)
            QVERIFY(field(history, row, "entryId").toUInt() != oldest);

        const auto live = notify(0, "Active across off and on", 800);
        QVERIFY(live.isValid());
        renderer.setEnabled(false);
        QVERIFY(config_.setEnabled(bus_, false));
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        QTRY_VERIFY(!renderer.historyEnabled());
        QCOMPARE(renderer.historyCount(), 0);
        QCOMPARE(renderer.activeCount(), 1);
        QVERIFY(config_.setEnabled(bus_, true));
        QTRY_VERIFY(renderer.historyEnabled());
        QTRY_VERIFY(events_.closed.contains(std::make_pair(live.value(), 1U)));
        QCOMPARE(renderer.historyCount(), 0);
    }

    void historyFollowsOnlyTheSelectedConfigBroker()
    {
        using namespace HyprShelld;
        QProcess preferencesBroker;
        preferencesBroker.start("dbus-daemon", {"--nofork", "--print-address=1",
            "--config-file=" + qEnvironmentVariable("HYPRSHELLD_TEST_BUS_CONFIG")});
        QVERIFY(preferencesBroker.waitForStarted(3000));
        QVERIFY(preferencesBroker.canReadLine() || preferencesBroker.waitForReadyRead(3000));
        const QString configAddress = QString::fromUtf8(preferencesBroker.readLine()).trimmed();
        auto preferencesBus = QDBusConnection::connectToBus(configAddress, "notification-test-config");
        QVERIFY(preferencesBus.isConnected());

        config_.enabled = true;
        QVERIFY(config_.publish(bus_)); // Not the selected policy authority.
        QVERIFY(startServer(configAddress));
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available());
        const auto early = notify(0, "No selected policy owner", 40);
        QVERIFY(early.isValid());
        QTRY_VERIFY(events_.closed.contains(std::make_pair(early.value(), 1U)));
        QVERIFY(!renderer.historyEnabled());
        QCOMPARE(renderer.historyCount(), 0);

        HistoryConfig selected;
        selected.enabled = true;
        QVERIFY(selected.publish(preferencesBus));
        QTRY_VERIFY(renderer.historyEnabled());
        QVERIFY(config_.setEnabled(bus_, false));
        QVERIFY(notify(0, "Separate policy broker", 40).isValid());
        QTRY_COMPARE(renderer.historyCount(), 1);
        stop(preferencesBroker);
        QTRY_VERIFY(!renderer.historyEnabled());
        QCOMPARE(renderer.historyCount(), 0);
        QVERIFY(renderer.available());
        const auto live = notify(0, "Active delivery still works", 0);
        QVERIFY(live.isValid());
        QTRY_COMPARE(renderer.notificationId(), live.value());
        QDBusConnection::disconnectFromBus("notification-test-config");
    }

    void historyRevocationAndServiceRestart()
    {
        using namespace HyprShelld;
        config_.enabled = true;
        QVERIFY(config_.publish(bus_));
        QVERIFY(startServer());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QTRY_VERIFY(renderer.available() && renderer.historyEnabled());
        QVERIFY(notify(0, "Invalidate", 35).isValid());
        QTRY_COMPARE(renderer.historyCount(), 1);
        config_.enabled = false;
        auto invalid = QDBusMessage::createSignal(configPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                  QStringLiteral("PropertiesChanged"));
        invalid << configName << QVariantMap() << QStringList{historyProperty};
        QVERIFY(bus_.send(invalid));
        QTRY_VERIFY(!renderer.historyEnabled());
        QCOMPARE(renderer.historyCount(), 0);
        QVERIFY(config_.setEnabled(bus_, true));
        QTRY_VERIFY(renderer.historyEnabled());
        QVERIFY(notify(0, "Config owner lost", 35).isValid());
        QTRY_COMPARE(renderer.historyCount(), 1);
        QVERIFY(bus_.unregisterService(configName));
        QTRY_VERIFY(!renderer.historyEnabled());
        QCOMPARE(renderer.historyCount(), 0);
        QVERIFY(bus_.registerService(configName));
        QTRY_VERIFY(renderer.historyEnabled());
        QVERIFY(notify(0, "Service restart", 35).isValid());
        QTRY_COMPARE(renderer.historyCount(), 1);
        stop(daemon_);
        QTRY_VERIFY(!renderer.available());
        QCOMPARE(renderer.historyCount(), 0);
        QVERIFY(!renderer.historyEnabled());
        QVERIFY(startServer());
        QTRY_VERIFY(renderer.available() && renderer.historyEnabled());
        QCOMPARE(renderer.historyCount(), 0);
    }

    void rendererClearsOnServiceLoss()
    {
        using namespace HyprShelld;
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        NotificationBannerClient renderer;
        renderer.setEnabled(true);
        QVERIFY(startServer());
        QTRY_VERIFY(renderer.available());
        const auto first = notify(0, "Old server", 0);
        QVERIFY(first.isValid());
        QTRY_COMPARE(renderer.notificationId(), first.value());
        QTRY_VERIFY(renderer.available());
        QTRY_COMPARE(renderer.activeCount(), 1);
        const int keyRole = renderer.roleNames().key("entryKey");
        const auto staleKey = renderer.data(renderer.index(0), keyRole).toString();
        QVERIFY(!staleKey.isEmpty());
        stop(daemon_);
        QTRY_COMPARE(renderer.notificationId(), 0U);
        QVERIFY(!renderer.available());
        QCOMPARE(renderer.activeCount(), 0);
        QVERIFY(renderer.summary().isEmpty());
        QVERIFY(startServer());
        QTRY_VERIFY(renderer.available());
        const auto next = notify(first.value(), "Restarted server", 0);
        QVERIFY(next.isValid());
        QTRY_COMPARE(renderer.summary(), QStringLiteral("Restarted server"));
        QTRY_VERIFY(renderer.available());
        QCOMPARE(renderer.activeCount(), 1);
        QCOMPARE(next.value(), first.value());
        QVERIFY(renderer.data(renderer.index(0), keyRole).toString() != staleKey);
        renderer.dismissNotification(staleKey);
        QCOMPARE(renderer.notificationId(), next.value());
        QCOMPARE(call("CloseNotification", {next.value()}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(renderer.notificationId(), 0U);
    }

    void libnotifyClient_data()
    {
        QTest::addColumn<bool>("dismissInCenter");
        QTest::newRow("application-close") << false;
        QTest::newRow("user-dismiss") << true;
    }

    void libnotifyClient()
    {
        QFETCH(bool, dismissInCenter);
        QVERIFY2(startServer(), daemon_.readAllStandardError().constData());
        qputenv("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address_.toUtf8());
        HyprShelld::NotificationBannerClient renderer;
        renderer.setEnabled(dismissInCenter);
        if (dismissInCenter) {
            QTRY_VERIFY(renderer.available());
            QCOMPARE(renderer.activeCount(), 0);
        }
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
        if (dismissInCenter) {
            QTRY_COMPARE(renderer.summary(), QStringLiteral("Updated"));
            QCOMPARE(renderer.activeCount(), 1);
            const int keyRole = renderer.roleNames().key("entryKey");
            renderer.dismissNotification(renderer.data(renderer.index(0), keyRole).toString());
        } else {
            QCOMPARE(call("CloseNotification", {id}).type(), QDBusMessage::ReplyMessage);
        }
        QVERIFY(client.waitForFinished(4000));
        QCOMPARE(client.exitStatus(), QProcess::NormalExit);
        QCOMPARE(client.exitCode(), 0);
        QTRY_COMPARE(events_.closed.size(), 1);
        QCOMPARE(events_.closed.front(), std::make_pair(id, dismissInCenter ? 2U : 3U));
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
