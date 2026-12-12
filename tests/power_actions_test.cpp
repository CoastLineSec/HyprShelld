#include "power_actions.h"
#include "config/idle_lock_config.h"

#include <QFile>

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QLocalServer>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>

using namespace HyprShelld;

struct LoginSession {
    uint uid;
    QString sessionClass;
};
Q_DECLARE_METATYPE(LoginSession)

QDBusArgument &operator<<(QDBusArgument &row, const LoginSession &s)
{
    row.beginStructure();
    row << QString("1") << s.uid << QString("user") << QString("seat0") << uint(25)
        << s.sessionClass << QString("tty1") << false << quint64(0) << QDBusObjectPath("/session/one");
    row.endStructure();
    return row;
}

const QDBusArgument &operator>>(const QDBusArgument &row, LoginSession &s)
{
    QString id, name, seat, tty;
    uint leader;
    bool idle;
    quint64 since;
    QDBusObjectPath path;
    row.beginStructure();
    row >> id >> s.uid >> name >> seat >> leader >> s.sessionClass >> tty >> idle >> since >> path;
    row.endStructure();
    return row;
}

class Providers final : public QDBusVirtualObject {
public:
    QString blockers, weakBlockers;
    QString sleep = "yes";
    QString hibernate = "yes";
    QString lockPreferences;
    int idlePid = -1; // An unloaded unit is the default for an opted-out desktop.
    QList<LoginSession> sessions;
    QStringList permissions, probes;
    QMap<QString, QString> grants;
    QDBusMessage heldPrompt;
    bool holdPrompt = false;
    int capabilityReads = 0;
    QString restart = "yes";
    QString shutdown = "yes";
    int locks = 0;
    int sleeps = 0;
    int hibernations = 0;
    void answer(const QDBusConnection &bus, bool allow)
    {
        QDBusArgument result;
        result.beginStructure();
        result << allow << false << QMap<QString, QString>{};
        result.endStructure();
        bus.send(heldPrompt.createReply(QVariant::fromValue(result)));
        heldPrompt = {};
    }
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        const auto method = message.member();
        if (method == "Get" && message.arguments().value(1) == "BlockInhibited")
            return bus.send(message.createReply(QVariant::fromValue(QDBusVariant(blockers))));
        if (method == "Get" && message.arguments().value(1) == "BlockWeakInhibited")
            return bus.send(message.createReply(QVariant::fromValue(QDBusVariant(weakBlockers))));
        if (method == "Get" && message.arguments().value(1) == "IdleLockSettingsJson")
            return bus.send(message.createReply(QVariant::fromValue(QDBusVariant(lockPreferences))));
        if (method == "GetUnit" && message.arguments() == QVariantList{"hyprshelld-hypridle.service"}) {
            if (idlePid < 0)
                return bus.send(message.createErrorReply("org.freedesktop.systemd1.NoSuchUnit", "Unit not loaded"));
            return bus.send(message.createReply(QVariant::fromValue(QDBusObjectPath("/org/freedesktop/systemd1/unit/idle"))));
        }
        if (method == "Get" && message.path() == "/org/freedesktop/systemd1/unit/idle"
            && message.arguments() == QVariantList({"org.freedesktop.systemd1.Service", "MainPID"}))
            return bus.send(message.createReply(QVariant::fromValue(QDBusVariant(QVariant::fromValue(uint(idlePid))))));
        if (method == "ListSessionsEx")
            return bus.send(message.createReply(QVariant::fromValue(sessions)));
        if (method == "CheckAuthorization" && message.interface() == "org.freedesktop.PolicyKit1.Authority"
            && message.signature() == "(sa{sv})sa{ss}us") {
            const auto args = message.arguments();
            const auto subject = args.first().value<QDBusArgument>();
            QString kind;
            QVariantMap details;
            subject.beginStructure();
            subject >> kind >> details;
            subject.endStructure();
            const bool interactive = message.isInteractiveAuthorizationAllowed();
            const QString permission = args.at(1).toString();
            if (kind != "system-bus-name" || details != QVariantMap{{"name", message.service()}}
                || args.at(3).toUInt() != uint(interactive) || args.at(4).toString().isEmpty() == interactive)
                return bus.send(message.createErrorReply(QDBusError::InvalidArgs, "Unexpected permission request"));
            if (!interactive) {
                probes << permission;
                const auto state = grants.value(permission, "challenge");
                QDBusArgument result;
                result.beginStructure();
                result << (state == "yes") << (state == "challenge") << QMap<QString, QString>{};
                result.endStructure();
                return bus.send(message.createReply(QVariant::fromValue(result)));
            }
            permissions << permission;
            message.setDelayedReply(true);
            heldPrompt = message;
            if (!holdPrompt)
                answer(bus, false);
            return true;
        }
        if (method == "CanHibernate") {
            ++capabilityReads;
            if (hibernate.isEmpty())
                return bus.send(message.createErrorReply(QDBusError::UnknownMethod, "No Hibernate provider"));
            return bus.send(message.createReply(hibernate));
        }
        if (method == "CanSuspend") {
            ++capabilityReads;
            return bus.send(message.createReply(sleep));
        }
        if (method == "CanReboot") return bus.send(message.createReply(restart));
        if (method == "CanPowerOff") return bus.send(message.createReply(shutdown));
        if (method == "GetUnitFileState" && message.arguments() == QVariantList{"hyprshelld-lock.service"})
            return bus.send(message.createReply("static"));
        if (method == "StartUnit" && message.arguments() == QVariantList({"hyprshelld-lock.service", "fail"})) {
            ++locks;
            return bus.send(message.createReply(QVariant::fromValue(QDBusObjectPath("/org/freedesktop/systemd1/job/1"))));
        }
        if ((method == "SuspendWithFlags" || method == "HibernateWithFlags") && message.signature() == "t" && message.arguments().first().toULongLong() == 1
            && message.isInteractiveAuthorizationAllowed()) {
            if (method == "SuspendWithFlags") ++sleeps;
            else ++hibernations;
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
        qDBusRegisterMetaType<LoginSession>();
        qDBusRegisterMetaType<QList<LoginSession>>();
        QVERIFY(fixture_.registerVirtualObject("/org/freedesktop/PolicyKit1/Authority", &providers_));
        QVERIFY(fixture_.registerService("org.freedesktop.PolicyKit1"));
        QVERIFY(fixture_.registerVirtualObject("/org/freedesktop/login1", &providers_));
        QVERIFY(fixture_.registerVirtualObject("/org/freedesktop/systemd1", &providers_));
        QVERIFY(fixture_.registerVirtualObject("/org/freedesktop/systemd1/unit/idle", &providers_));
        QVERIFY(fixture_.registerVirtualObject("/org/hyprshelld/Config1", &providers_));
        QVERIFY(fixture_.registerService("org.hyprshelld.Config1"));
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
        providers_.sleep = providers_.hibernate = providers_.restart = providers_.shutdown = "yes";
        providers_.locks = providers_.sleeps = providers_.hibernations = 0;
        providers_.lockPreferences = idleLockConfigToJson({});
        providers_.idlePid = -1;
        providers_.sessions = {{geteuid(), "user"}, {geteuid() + 1, "greeter"}};
        providers_.permissions.clear();
        providers_.probes.clear();
        providers_.grants.clear();
        providers_.holdPrompt = false;
        client_ = std::make_unique<PowerActions>(bus_, bus_, utility_, runner_);
        client_->setActive(true);
        QTRY_COMPARE(client_->unavailableReasons().size(), 6);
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

    void hibernateCapability_data()
    {
        QTest::addColumn<QString>("result");
        QTest::addColumn<bool>("supported");
        QTest::addColumn<bool>("allowed");
        for (const auto &value : QStringList{"yes", "challenge", "no", "inhibited", "inhibitor-blocked",
                 "challenge-inhibitor-blocked", "na", "unexpected", ""}) {
            const bool allowed = value == "yes" || value == "challenge";
            const bool supported = allowed || value == "no" || value.contains("inhibit");
            QTest::newRow(value.isEmpty() ? "missing" : qPrintable(value)) << value << supported << allowed;
        }
    }

    void hibernateCapability()
    {
        QFETCH(QString, result);
        QFETCH(bool, supported);
        QFETCH(bool, allowed);
        QVERIFY(client_->hibernateSupported());
        providers_.hibernate = result;
        QSignalSpy done(client_.get(), &PowerActions::finished);
        client_->request("hibernate");
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(client_->hibernateSupported(), supported);
        QCOMPARE(done.last(), QVariantList({"hibernate", allowed}));
        QCOMPARE(providers_.hibernations, int(allowed));
        QCOMPARE(providers_.locks, 0);
        QCOMPARE(providers_.sleeps, 0);
        QVERIFY(!QFile::exists(output_));
    }

    void sleepChecksAppliedPolicy_data()
    {
        QTest::addColumn<QString>("action");
        QTest::newRow("suspend") << QString("suspend");
        QTest::newRow("hibernate") << QString("hibernate");
    }

    void sleepChecksAppliedPolicy()
    {
        QFETCH(QString, action);
        QSignalSpy done(client_.get(), &PowerActions::finished);
        const auto request = [&](bool shouldSend) {
            const int count = done.size();
            const int sent = providers_.sleeps + providers_.hibernations;
            client_->request(action);
            QTRY_COMPARE(done.size(), count + 1);
            QCOMPARE(done.last(), QVariantList({action, shouldSend}));
            QCOMPARE(providers_.sleeps + providers_.hibernations, sent + int(shouldSend));
        };
        providers_.lockPreferences = "{}";
        request(false);
        QVERIFY(client_->errorText().contains("Lock & Login"));

        IdleLockConfig config{.enabled = true, .timeoutMinutes = 17, .lockBeforeSleep = true};
        providers_.lockPreferences = idleLockConfigToJson(config);
        providers_.hibernate = providers_.sleep = "challenge";
        request(false);
        QVERIFY(client_->errorText().contains("authentication"));
        QCOMPARE(providers_.locks, 0);

        const auto idleDir = directory_.filePath("hyprshelld-idle");
        QVERIFY(QDir().mkpath(idleDir));
        QVERIFY(QFile::setPermissions(idleDir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto writeReceipt = [&](int pid, const IdleLockConfig &applied) {
            QFile file(idleDir + "/preferences.json");
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
            QVERIFY(file.write(QJsonDocument(QJsonObject{{"pid", QString::number(pid)},
                {"preferences", idleLockConfigToObject(applied)}}).toJson()) > 0);
        };
        providers_.idlePid = 123;
        writeReceipt(123, config);
        config.lockBeforeSleep = false;
        providers_.lockPreferences = idleLockConfigToJson(config);
        request(false); // A live worker is still configured to lock for sleep.
        writeReceipt(124, config);
        request(false); // A receipt from a previous worker cannot allow an early sleep.
        writeReceipt(123, config);
        request(true);
        providers_.weakBlockers = "sleep";
        request(false);
        QVERIFY(client_->hibernateSupported());
        providers_.weakBlockers.clear();
        providers_.idlePid = 0;
        request(true); // A loaded idle unit without a running process poses no conflict.
        QCOMPARE(providers_.locks, 0);
    }

    void guardedSleepAuthentication_data()
    {
        QTest::addColumn<QString>("action");
        QTest::addColumn<QString>("outcome");
        QTest::addColumn<QString>("reason");
        for (const auto &action : QStringList{"suspend", "hibernate"}) {
            const auto row = [&](const QString &outcome, const QString &reason) {
                QTest::newRow(qPrintable(action + "-" + outcome)) << action << outcome << reason;
            };
            row("cancel", "cancelled or denied");
            row("one-time", "did not retain");
            row("became-blocked", "blocking");
            row("policy-changed", "policy changed");
            row("retained", "did not confirm"); // Only the missing compositor prevents the lock.
            row("unknown-scope", "active login sessions");
        }
    }

    void guardedSleepAuthentication()
    {
        QFETCH(QString, action);
        QFETCH(QString, outcome);
        QFETCH(QString, reason);
        IdleLockConfig config{.enabled = true, .timeoutMinutes = 10, .lockBeforeSleep = true};
        providers_.lockPreferences = idleLockConfigToJson(config);
        providers_.hibernate = providers_.sleep = "challenge";
        providers_.holdPrompt = true;
        if (outcome == "unknown-scope")
            providers_.sessions.append({geteuid() + 1, "user-light"});
        providers_.sessions.append({geteuid() + 1, "background"});
        client_->setActive(false);
        client_->setActive(true);
        QTRY_COMPARE(client_->unavailableReasons().size(), 6);
        QVERIFY(client_->unavailableReasons().value(action).toString().isEmpty());
        QVERIFY(providers_.permissions.isEmpty());
        QSignalSpy done(client_.get(), &PowerActions::finished);
        client_->request(action);
        if (outcome != "unknown-scope") {
            QTRY_COMPARE(providers_.permissions, QStringList{"org.freedesktop.login1." + action});
            QCOMPARE(providers_.locks, 0);
            const auto reads = providers_.capabilityReads;
            if (outcome == "retained" || outcome == "policy-changed")
                providers_.sleep = providers_.hibernate = "yes";
            if (outcome == "became-blocked")
                providers_.weakBlockers = "sleep";
            if (outcome == "policy-changed") {
                config.lockBeforeSleep = false;
                providers_.lockPreferences = idleLockConfigToJson(config);
            }
            providers_.answer(fixture_, outcome != "cancel");
            if (outcome != "cancel") QTRY_VERIFY(providers_.capabilityReads > reads);
        }
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.first(), QVariantList({action, false}));
        QVERIFY2(client_->errorText().contains(reason), qPrintable(client_->errorText()));
        QCOMPARE(providers_.permissions.size(), outcome == "unknown-scope" ? 0 : 1);
        QCOMPARE(providers_.sleeps + providers_.hibernations + providers_.locks, 0);
    }

    void multiUserSleepAuthentication_data()
    {
        QTest::addColumn<QString>("action");
        QTest::addColumn<QString>("outcome");
        QTest::addColumn<QString>("reason");
        for (const auto &action : QStringList{"suspend", "hibernate"}) {
            const auto row = [&](const QString &outcome, const QString &reason) {
                QTest::newRow(qPrintable(action + "-" + outcome)) << action << outcome << reason;
            };
            row("cancel", "cancelled or denied");
            row("one-time", "did not retain");
            row("multi-only", "did not confirm");
            row("both", "did not confirm");
            row("multi-already-granted", "blocking");
            row("ordinary-denied", "Could not confirm");
            row("scope-changed", "active logins changed");
        }
    }

    void multiUserSleepAuthentication()
    {
        QFETCH(QString, action);
        QFETCH(QString, outcome);
        QFETCH(QString, reason);
        const QString ordinary = "org.freedesktop.login1." + action;
        const QString multiple = ordinary + "-multiple-sessions";
        providers_.sessions.append({geteuid() + 1, action == "suspend" ? "user" : "user-early"});
        providers_.lockPreferences = idleLockConfigToJson({.enabled = true, .timeoutMinutes = 10, .lockBeforeSleep = true});
        providers_.hibernate = providers_.sleep = "challenge";
        providers_.holdPrompt = true;
        if (outcome == "multi-already-granted")
            providers_.grants[multiple] = "yes";
        client_->setActive(false);
        client_->setActive(true);
        QTRY_COMPARE(client_->unavailableReasons().size(), 6);
        QVERIFY(providers_.probes.isEmpty());
        QVERIFY(providers_.permissions.isEmpty());

        QSignalSpy done(client_.get(), &PowerActions::finished);
        client_->request(action);
        QStringList expected;
        if (outcome != "multi-already-granted") {
            expected << multiple;
            QTRY_COMPARE(providers_.permissions, expected);
            if (outcome != "one-time")
                providers_.grants[multiple] = "yes";
            if (outcome == "multi-only")
                providers_.sleep = providers_.hibernate = "yes";
            if (outcome == "ordinary-denied")
                providers_.grants[ordinary] = "no";
            if (outcome == "scope-changed")
                providers_.sessions.removeLast();
            providers_.answer(fixture_, outcome != "cancel");
        }
        if (outcome == "both" || outcome == "multi-already-granted") {
            expected << ordinary;
            QTRY_COMPARE(providers_.permissions, expected);
            providers_.sleep = providers_.hibernate = "yes";
            if (outcome == "multi-already-granted")
                providers_.weakBlockers = "sleep";
            providers_.answer(fixture_, true);
        }
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.first(), QVariantList({action, false}));
        QVERIFY2(client_->errorText().contains(reason), qPrintable(client_->errorText()));
        QCOMPARE(providers_.permissions, expected);
        for (const auto &permission : providers_.probes)
            QVERIFY(permission == ordinary || permission == multiple);
        QCOMPARE(providers_.sleeps + providers_.hibernations + providers_.locks, 0);
    }

    void confirmedAuthorizationOutlivesPopup()
    {
        providers_.lockPreferences = idleLockConfigToJson({.enabled = true, .timeoutMinutes = 10, .lockBeforeSleep = true});
        providers_.hibernate = "challenge";
        providers_.holdPrompt = true;
        client_->request("hibernate");
        QTRY_COMPARE(providers_.permissions.size(), 1);
        client_.reset();
        PowerActions other(bus_, bus_, utility_, runner_);
        other.setActive(true);
        QSignalSpy done(&other, &PowerActions::finished);
        other.request("hibernate");
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(other.errorText().contains("already in progress"));
        QCOMPARE(providers_.permissions.size(), 1);
        const auto reads = providers_.capabilityReads;
        providers_.weakBlockers = "sleep";
        providers_.answer(fixture_, true);
        QTRY_VERIFY(providers_.capabilityReads > reads);
        QCOMPARE(providers_.locks + providers_.hibernations, 0);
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
        QTRY_COMPARE(client_->unavailableReasons().size(), 6);
        QCOMPARE(done.size(), 0);
        QVERIFY(!client_->busy());
        QVERIFY(!QFile::exists(output_));
    }
};

QTEST_GUILESS_MAIN(PowerActionsTest)
#include "power_actions_test.moc"
