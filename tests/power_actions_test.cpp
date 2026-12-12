#include "power_actions.h"

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QLocalServer>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;

class Providers final : public QDBusVirtualObject {
public:
    QString blockers, weakBlockers;
    QString sleep = "yes";
    QString restart = "yes";
    QString shutdown = "yes";
    int locks = 0;
    int sleeps = 0;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        const auto method = message.member();
        if (method == "Get" && message.arguments().value(1) == "BlockInhibited")
            return bus.send(message.createReply(QVariant::fromValue(QDBusVariant(blockers))));
        if (method == "Get" && message.arguments().value(1) == "BlockWeakInhibited")
            return bus.send(message.createReply(QVariant::fromValue(QDBusVariant(weakBlockers))));
        if (method == "CanSuspend") return bus.send(message.createReply(sleep));
        if (method == "CanReboot") return bus.send(message.createReply(restart));
        if (method == "CanPowerOff") return bus.send(message.createReply(shutdown));
        if (method == "GetUnitFileState" && message.arguments() == QVariantList{"hyprshelld-lock.service"})
            return bus.send(message.createReply("static"));
        if (method == "StartUnit" && message.arguments() == QVariantList({"hyprshelld-lock.service", "fail"})) {
            ++locks;
            return bus.send(message.createReply(QVariant::fromValue(QDBusObjectPath("/org/freedesktop/systemd1/job/1"))));
        }
        if (method == "SuspendWithFlags" && message.signature() == "t" && message.arguments().first().toULongLong() == 1
            && message.isInteractiveAuthorizationAllowed()) {
            ++sleeps;
            return bus.send(message.createReply());
        }
        return bus.send(message.createErrorReply(QDBusError::UnknownMethod, "Unknown fixture method"));
    }
};

class PowerActionsTest : public QObject {
    Q_OBJECT
    QTemporaryDir directory_;
    QLocalServer compositor_, wayland_;
    Providers providers_;
    QDBusConnection fixture_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "power-fixture");
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    std::unique_ptr<PowerActions> client_;
    QString runner_, utility_, output_;

    QStringList readLaunch() const
    {
        QFile file(output_);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(directory_.isValid());
        QVERIFY(fixture_.registerVirtualObject("/org/freedesktop/login1", &providers_));
        QVERIFY(fixture_.registerVirtualObject("/org/freedesktop/systemd1", &providers_));
        QVERIFY(fixture_.registerService("org.freedesktop.login1"));
        QVERIFY(fixture_.registerService("org.freedesktop.systemd1"));
        qputenv("XDG_RUNTIME_DIR", directory_.path().toUtf8());
        qputenv("WAYLAND_DISPLAY", "wayland-test");
        qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test");
        QVERIFY(QDir(directory_.path()).mkpath("hypr/test"));
        QVERIFY(compositor_.listen(directory_.filePath("hypr/test/.socket.sock")));
        QVERIFY(wayland_.listen(directory_.filePath("wayland-test")));
        runner_ = directory_.filePath("runner");
        utility_ = directory_.filePath("hyprshutdown");
        output_ = directory_.filePath("arguments");
        QFile runner(runner_);
        QVERIFY(runner.open(QIODevice::WriteOnly));
        runner.write("#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$XDG_RUNTIME_DIR/arguments\"\n");
        runner.close();
        QVERIFY(runner.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        QVERIFY(QFile::copy(runner_, utility_));
    }

    void init()
    {
        QFile::remove(output_);
        providers_.blockers.clear();
        providers_.weakBlockers.clear();
        providers_.sleep = providers_.restart = providers_.shutdown = "yes";
        providers_.locks = providers_.sleeps = 0;
        client_ = std::make_unique<PowerActions>(bus_, bus_, utility_, runner_);
        client_->setActive(true);
        QTRY_COMPARE(client_->unavailableReasons().size(), 5);
    }

    void cleanup() { client_.reset(); }

    void gracefulActions_data()
    {
        QTest::addColumn<QString>("action");
        QTest::newRow("logout") << QString("logout");
        QTest::newRow("restart") << QString("reboot");
        QTest::newRow("shutdown") << QString("poweroff");
    }

    void gracefulActions()
    {
        QFETCH(QString, action);
        QSignalSpy finished(client_.get(), &PowerActions::finished);
        client_->request(action);
        client_->request("suspend");
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished.first(), QVariantList({action, true}));
        const auto args = readLaunch();
        QVERIFY(args.contains("--unit=hyprshelld-power-transition.service"));
        QVERIFY(args.contains("--property=ExitType=cgroup"));
        QVERIFY(args.contains("--slice=app.slice"));
        QVERIFY(args.contains("--service-type=exec"));
        QVERIFY(args.contains("--setenv=HYPRLAND_INSTANCE_SIGNATURE"));
        const int program = args.indexOf("--") + 1;
        QCOMPARE(args.value(program), utility_);
        QCOMPARE(args.value(program + 1), "--no-fork");
        QCOMPARE(args.value(program + 2), "--top-label");
        if (action == "logout") {
            QCOMPARE(args.size(), program + 4);
        } else {
            QCOMPARE(args.size(), program + 6);
            QCOMPARE(args.value(program + 4), "--post-cmd");
            QCOMPARE(args.last(), "/usr/bin/systemctl --no-ask-password --check-inhibitors=yes " + action);
        }
        QCOMPARE(providers_.sleeps, 0);
    }

    void rechecksBlockAndPolicyBeforeClosingApps()
    {
        const auto available = client_->unavailableReasons();
        QVERIFY(available.value("reboot").toString().isEmpty());
        QSignalSpy done(client_.get(), &PowerActions::finished);
        providers_.blockers = "shutdown:idle";
        client_->request("reboot");
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last(), QVariantList({"reboot", false}));
        QVERIFY(!client_->errorText().isEmpty());
        providers_.blockers.clear();
        providers_.weakBlockers = "shutdown";
        client_->request("poweroff");
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.last(), QVariantList({"poweroff", false}));
        providers_.weakBlockers.clear();
        providers_.shutdown = "challenge";
        client_->request("poweroff");
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(done.last(), QVariantList({"poweroff", false}));
        QVERIFY(!QFile::exists(output_));
    }

    void delegatesSleepAndLockToTheirOwners()
    {
        QSignalSpy done(client_.get(), &PowerActions::finished);
        providers_.sleep = "challenge";
        client_->request("suspend");
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last(), QVariantList({"suspend", true}));
        QCOMPARE(providers_.sleeps, 1);
        client_->request("lock");
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.last(), QVariantList({"lock", true}));
        QCOMPARE(providers_.locks, 1);
        providers_.blockers = "sleep";
        client_->request("suspend");
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(done.last(), QVariantList({"suspend", false}));
        QCOMPARE(providers_.sleeps, 1);
        QVERIFY(!QFile::exists(output_));
    }

    void confirmedDispatchOutlivesThePopup()
    {
        const auto marker = directory_.filePath("launch-started");
        const auto delayed = directory_.filePath("delayed-runner");
        QFile runner(delayed);
        QVERIFY(runner.open(QIODevice::WriteOnly));
        runner.write("#!/bin/sh\ntouch \"$XDG_RUNTIME_DIR/launch-started\"\nsleep .4\n"
                     "printf 'finished' > \"$XDG_RUNTIME_DIR/arguments\"\n");
        runner.close();
        QVERIFY(runner.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        client_ = std::make_unique<PowerActions>(bus_, bus_, utility_, delayed);
        client_->setActive(true);
        client_->request("logout");
        QTRY_VERIFY(QFile::exists(marker));
        client_.reset();
        QTRY_VERIFY(QFile::exists(output_));
        QCOMPARE(readLaunch(), QStringList{"finished"});
    }

    void absentUtilityDoesNotFallback()
    {
        client_ = std::make_unique<PowerActions>(bus_, bus_, directory_.filePath("missing"), runner_);
        client_->setActive(true);
        QSignalSpy done(client_.get(), &PowerActions::finished);
        client_->request("logout");
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last(), QVariantList({"logout", false}));
        QVERIFY(client_->errorText().contains("hyprshutdown"));
        QVERIFY(!QFile::exists(output_));
    }

    void dismissingWhileCheckingCancelsAndUnknownActionsAreIgnored()
    {
        QSignalSpy done(client_.get(), &PowerActions::finished);
        client_->request("restart --now");
        QVERIFY(!client_->busy());
        client_->request("poweroff");
        client_->setActive(false);
        client_->setActive(true);
        QTRY_COMPARE(client_->unavailableReasons().size(), 5);
        QCOMPARE(done.size(), 0);
        QVERIFY(!client_->busy());
        QVERIFY(!QFile::exists(output_));
    }
};

QTEST_GUILESS_MAIN(PowerActionsTest)
#include "power_actions_test.moc"
