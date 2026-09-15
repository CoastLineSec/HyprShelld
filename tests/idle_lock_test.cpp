#include "lock_login/idle_controller.h"
#include "lock_login/idle_process.h"
#include "qml/HyprShelld/Client/idle_lock_client.h"

#include <QDBusVirtualObject>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <unistd.h>

using namespace HyprShelld;

namespace {
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString managerPath = QStringLiteral("/org/freedesktop/systemd1");
const QString idlePath = managerPath + QStringLiteral("/unit/hyprshelld_2dhypridle_2eservice");
const QString targetPath = managerPath + QStringLiteral("/unit/hyprshelld_2etarget");
const QString runtimePath = QStringLiteral("/org/hyprshelld/Coordinator1/IdleLock");

bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        && file.write(bytes) == bytes.size();
}

QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

class FakeServices final : public QDBusVirtualObject {
    Q_OBJECT
public:
    IdleLockConfig config;
    QString rawConfig;
    QString target = QStringLiteral("active");
    QString state = QStringLiteral("inactive");
    QString unitId = QStringLiteral("hyprshelld-hypridle.service");
    QString loadState = QStringLiteral("loaded");
    uint pid = 0;
    int starts = 0;
    int stops = 0;
    int restarts = 0;
    int resets = 0;
    int retries = 0;
    bool reject = false;
    bool hold = false;
    QStringList controlled;
    QString runtimeJson = QStringLiteral("{\"version\":1,\"status\":\"off\",\"message\":\"Automatic locking is off.\"}");
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.path() == configPath && message.member() == u"Get"
            && message.arguments() == QVariantList{QStringLiteral("org.hyprshelld.Config1"), QStringLiteral("IdleLockSettingsJson")}) {
            connection.send(message.createReply({QVariant::fromValue(QDBusVariant(rawConfig.isEmpty() ? idleLockConfigToJson(config) : rawConfig))}));
            return true;
        }
        if (message.path() == runtimePath) {
            if (message.member() == u"Get") {
                connection.send(message.createReply({QVariant::fromValue(QDBusVariant(runtimeJson))}));
            } else if (message.member() == u"Retry") {
                ++retries;
                if (!hold) connection.send(message.createReply());
            } else return false;
            return true;
        }
        if (message.path() == managerPath && message.member() == u"LoadUnit") {
            if (message.arguments() != QVariantList{unitId}) return false;
            connection.send(message.createReply({QVariant::fromValue(QDBusObjectPath(idlePath))}));
            return true;
        }
        if (message.member() == u"GetAll") {
            QVariantMap values;
            if (message.path() == targetPath) {
                values = {{QStringLiteral("Id"), QStringLiteral("hyprshelld.target")},
                    {QStringLiteral("LoadState"), QStringLiteral("loaded")}, {QStringLiteral("ActiveState"), target}};
            } else if (message.path() == idlePath && message.arguments()[0] == QStringLiteral("org.freedesktop.systemd1.Unit")) {
                values = {{QStringLiteral("Id"), unitId}, {QStringLiteral("LoadState"), loadState}, {QStringLiteral("ActiveState"), state}};
            } else if (message.path() == idlePath && message.arguments()[0] == QStringLiteral("org.freedesktop.systemd1.Service")) {
                values = {{QStringLiteral("MainPID"), pid}};
            } else return false;
            connection.send(message.createReply({QVariant::fromValue(values)}));
            return true;
        }
        if (message.path() == managerPath) {
            const auto name = message.member();
            if (name != u"StartUnit" && name != u"StopUnit" && name != u"RestartUnit" && name != u"ResetFailedUnit")
                return false;
            controlled.append(message.arguments().first().toString());
            if (name == u"StartUnit") ++starts;
            if (name == u"StopUnit") ++stops;
            if (name == u"RestartUnit") ++restarts;
            if (name == u"ResetFailedUnit") ++resets;
            if (name != u"ResetFailedUnit" && message.arguments() != QVariantList{unitId, QStringLiteral("fail")})
                return false;
            if (hold) return true;
            if (reject) {
                connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.systemd1.UnitMasked"), QStringLiteral("PRIVATE ERROR SENTINEL")));
            } else if (name == u"ResetFailedUnit") {
                connection.send(message.createReply());
            } else {
                connection.send(message.createReply({QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/17")))}));
                state = name == u"StopUnit" ? QStringLiteral("inactive") : QStringLiteral("activating");
            }
            return true;
        }
        return false;
    }
};
}

class IdleLockTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(bus_.isConnected());
        for (const auto &name : {"org.hyprshelld.Config1", "org.freedesktop.systemd1", "org.hyprshelld.Coordinator1"})
            QVERIFY(bus_.registerService(QString::fromLatin1(name)));
        for (const auto &path : {configPath, managerPath, idlePath, targetPath, runtimePath})
            QVERIFY(bus_.registerVirtualObject(path, &services_));
    }
    void init()
    {
        directory_ = std::make_unique<QTemporaryDir>(QStringLiteral("/tmp/hsd-idle-test-XXXXXX"));
        QVERIFY(directory_->isValid());
        root_ = directory_->path();
        QVERIFY(QDir().mkdir(root_ + QStringLiteral("/proc")));
        services_.config = {};
        services_.rawConfig.clear();
        services_.target = QStringLiteral("active");
        services_.state = QStringLiteral("inactive");
        services_.unitId = QStringLiteral("hyprshelld-hypridle.service");
        services_.loadState = QStringLiteral("loaded");
        services_.pid = 0;
        services_.starts = services_.stops = services_.restarts = services_.resets = services_.retries = 0;
        services_.hold = services_.reject = false;
        services_.controlled.clear();
        services_.runtimeJson = QStringLiteral("{\"version\":1,\"status\":\"off\",\"message\":\"Automatic locking is off.\"}");
        bus_.unregisterService(QStringLiteral("org.freedesktop.ScreenSaver"));
    }
    void renderClosedCommands()
    {
        QVERIFY(renderIdleConfig({}, QStringLiteral("/usr/bin/hyprshelld-lock")).isEmpty());
        const auto bytes = renderIdleConfig({true, 5, true}, QStringLiteral("/usr/bin/hyprshelld-lock"));
        QVERIFY(bytes.contains("timeout = 300\n"));
        QVERIFY(bytes.contains("inhibit_sleep = 3\n"));
        QVERIFY(bytes.contains("before_sleep_cmd = '/usr/bin/hyprshelld-lock'"));
        QCOMPARE(bytes.count("'/usr/bin/hyprshelld-lock'"), 3);
        QVERIFY(!bytes.contains("unlock_cmd"));
        QVERIFY(!bytes.contains("dpms"));
        const auto noSleep = renderIdleConfig({true, 1440, false}, QStringLiteral("/prefix with space/hyprshelld-lock"));
        QVERIFY(noSleep.contains("timeout = 86400\n"));
        QVERIFY(noSleep.contains("inhibit_sleep = 0\n"));
        QVERIFY(!noSleep.contains("before_sleep_cmd"));
        for (const auto &path : {QStringLiteral("/tmp/x'evil"), QStringLiteral("/tmp/x\nsource=y"), QStringLiteral("/tmp/../bin/x"), QStringLiteral("/tmp/$x"), QStringLiteral("relative")})
            QVERIFY(renderIdleConfig({true, 5, true}, path).isEmpty());
        QVERIFY(renderIdleConfig({true, 0, true}, QStringLiteral("/usr/bin/hyprshelld-lock")).isEmpty());
    }
    void processOwnerRefusal_data()
    {
        QTest::addColumn<QByteArray>("name");
        for (const auto &name : {"hypridle", "swayidle", "xss-lock", "xautolock"})
            QTest::newRow(name) << QByteArray(name);
    }
    void processOwnerRefusal()
    {
        QFETCH(QByteArray, name);
        QVERIFY(QDir().mkdir(root_ + QStringLiteral("/proc/999999")));
        QVERIFY(write(root_ + QStringLiteral("/proc/999999/comm"), name + '\n'));
        QCOMPARE(observeIdleProcesses(root_ + QStringLiteral("/proc")), IdleOwnerObservation::Conflict);
        QCOMPARE(observeIdleProcesses(root_ + QStringLiteral("/proc"), 999999), IdleOwnerObservation::Clear);
        QCOMPARE(observeIdleProcesses(root_ + QStringLiteral("/missing")), IdleOwnerObservation::Unknown);
    }
    void defaultsNeverStart()
    {
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        QTRY_COMPARE(state(controller), QStringLiteral("off"));
        QCOMPARE(services_.starts, 0);
        QVERIFY(services_.controlled.isEmpty());
        controller.Retry();
        QTest::qWait(30);
        QCOMPARE(services_.starts, 0);
    }
    void stoppedShellNeverStarts()
    {
        services_.config.enabled = true;
        services_.target = QStringLiteral("inactive");
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        QTRY_COMPARE(state(controller), QStringLiteral("shell-stopped"));
        QCOMPARE(services_.starts, 0);
        services_.config.enabled = false;
        controller.Retry();
        QTRY_VERIFY(controller.snapshotJson().contains(QStringLiteral("automatic locking is off")));
        QVERIFY(!controller.snapshotJson().contains(QStringLiteral("will start")));
    }
    void configuredStartAndCoalescing()
    {
        services_.config.enabled = true;
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        controller.Retry(); controller.Retry(); controller.Retry();
        QTRY_COMPARE(services_.starts, 1);
        QTRY_COMPARE(state(controller), QStringLiteral("starting"));
        QCOMPARE(services_.controlled, QStringList{QStringLiteral("hyprshelld-hypridle.service")});
        QVERIFY(!controller.snapshotJson().contains(QStringLiteral("\"locked\"")));
    }
    void runningReceiptAndChangedSettings()
    {
        services_.config.enabled = true;
        services_.state = QStringLiteral("active");
        services_.pid = 999999;
        receipt(services_.pid, services_.config);
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        QTRY_COMPARE(state(controller), QStringLiteral("running"));
        QCOMPARE(services_.starts + services_.restarts, 0);
        QVERIFY(controller.snapshotJson().contains(QStringLiteral("not independently confirmed")));
        services_.config.timeoutMinutes = 7;
        controller.Retry();
        QTRY_COMPARE(services_.restarts, 1);
        QCOMPARE(services_.controlled, QStringList{QStringLiteral("hyprshelld-hypridle.service")});
    }
    void disableStopsOnlyIdle()
    {
        services_.state = QStringLiteral("active");
        services_.pid = 999999;
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        QTRY_COMPARE(services_.stops, 1);
        controller.Retry();
        QTRY_COMPARE(state(controller), QStringLiteral("off"));
        QCOMPARE(services_.controlled, QStringList{QStringLiteral("hyprshelld-hypridle.service")});
        QCOMPARE(services_.starts + services_.restarts, 0);
    }
    void foreignBusOwnerRefused()
    {
        QVERIFY(bus_.registerService(QStringLiteral("org.freedesktop.ScreenSaver")));
        services_.config.enabled = true;
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        QTRY_COMPARE(state(controller), QStringLiteral("external-owner"));
        QVERIFY(services_.controlled.isEmpty());
    }
    void competingOwnerStopsOnlyOwnCompanion()
    {
        QVERIFY(bus_.registerService(QStringLiteral("org.freedesktop.ScreenSaver")));
        services_.config.enabled = true;
        services_.state = QStringLiteral("active");
        services_.pid = 999999;
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        QTRY_COMPARE(services_.stops, 1);
        controller.Retry();
        QTRY_COMPARE(state(controller), QStringLiteral("external-owner"));
        QCOMPARE(services_.controlled, QStringList{QStringLiteral("hyprshelld-hypridle.service")});
    }
    void failedStartNeedsExplicitRetry()
    {
        services_.config.enabled = true;
        services_.reject = true;
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        QTRY_COMPARE(state(controller), QStringLiteral("failed"));
        QCOMPARE(services_.starts, 1);
        QVERIFY(!controller.snapshotJson().contains(QStringLiteral("PRIVATE")));
        QTest::qWait(2100);
        QCOMPARE(services_.starts, 1);
        services_.reject = false;
        services_.state = QStringLiteral("failed");
        controller.Retry();
        QTRY_COMPARE(services_.starts, 2);
        QCOMPARE(services_.resets, 1);
    }
    void malformedConfigDoesNotStopExistingIdle()
    {
        services_.rawConfig = QStringLiteral("{\"enabled\":true}");
        services_.state = QStringLiteral("active");
        services_.pid = 999999;
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        QTRY_VERIFY(controller.snapshotJson().contains(QStringLiteral("settings are unavailable")));
        QVERIFY(services_.controlled.isEmpty());
    }
    void ambiguousStartIsNotRetriedAutomatically()
    {
        services_.config.enabled = true;
        services_.hold = true;
        IdleLockController controller(client_, nullptr, root_, root_ + QStringLiteral("/proc"));
        controller.start();
        QTRY_COMPARE_WITH_TIMEOUT(state(controller), QStringLiteral("failed"), 2500);
        QCOMPARE(services_.starts, 1);
        services_.hold = false;
        QTest::qWait(2100);
        QCOMPARE(services_.starts, 1);
    }
    void clientPassiveAndMalformedStatus()
    {
        IdleLockClient client(client_, nullptr);
        QVERIFY(!client.available());
        client.retry();
        QCOMPARE(services_.retries, 0);
        client.refresh();
        QTRY_VERIFY(client.available());
        QCOMPARE(client.runtimeStatus(), QStringLiteral("off"));
        services_.runtimeJson = QStringLiteral("{\"version\":1,\"status\":\"locked\",\"message\":\"unsafe\"}");
        client.refresh();
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.runtimeStatus(), QStringLiteral("unavailable"));
        QCOMPARE(services_.retries, 0);
    }
    void clientRetryCoalescesAndOwnerLoss()
    {
        IdleLockClient client(client_, nullptr);
        client.setActive(true);
        QTRY_VERIFY(client.available());
        services_.hold = true;
        client.retry(); client.retry(); client.retry();
        QTRY_COMPARE(services_.retries, 1);
        QVERIFY(client.requestPending());
        QVERIFY(bus_.unregisterService(QStringLiteral("org.hyprshelld.Coordinator1")));
        QTRY_VERIFY(!client.available());
        QVERIFY(!client.requestPending());
        QVERIFY(!client.errorText().isEmpty());
        QVERIFY(bus_.registerService(QStringLiteral("org.hyprshelld.Coordinator1")));
        QTRY_VERIFY(client.available());
        QVERIFY(client.errorText().isEmpty());
    }
    void processDisabledNeverExecutes()
    {
        QProcess process;
        run(process);
        QTRY_COMPARE(process.state(), QProcess::NotRunning);
        QCOMPARE(process.exitCode(), EXIT_FAILURE);
        QVERIFY(!QFileInfo::exists(root_ + QStringLiteral("/native-result")));
    }
    void processExecutesExactNativeConfig()
    {
        services_.config = {true, 12, true};
        QProcess process;
        run(process);
        QTRY_COMPARE(process.state(), QProcess::NotRunning);
        QCOMPARE(process.exitCode(), EXIT_SUCCESS);
        const auto bytes = read(root_ + QStringLiteral("/native-result"));
        QCOMPARE(bytes, renderIdleConfig(services_.config, QStringLiteral("/usr/bin/hyprshelld-lock")));
        const auto receiptObject = QJsonDocument::fromJson(read(root_ + QStringLiteral("/hyprshelld-idle/preferences.json"))).object();
        QVERIFY(idleReceiptMatches(root_, receiptObject.value(QStringLiteral("pid")).toString().toLongLong(), services_.config));
        QVERIFY(!idleReceiptMatches(root_, 123, services_.config));
        QCOMPARE(QFileInfo(root_ + QStringLiteral("/hyprshelld-idle/hypridle.conf")).permissions()
            & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther), QFile::Permissions{});
    }
    void processForeignOwnerNeverExecutes()
    {
        services_.config.enabled = true;
        QVERIFY(bus_.registerService(QStringLiteral("org.freedesktop.ScreenSaver")));
        QProcess process;
        run(process);
        QTRY_COMPARE(process.state(), QProcess::NotRunning);
        QCOMPARE(process.exitCode(), EXIT_FAILURE);
        QVERIFY(!QFileInfo::exists(root_ + QStringLiteral("/native-result")));
    }
    void processLeaseSurvivesExec()
    {
        services_.config.enabled = true;
        QProcess first;
        run(first, true);
        QTRY_VERIFY(QFileInfo::exists(root_ + QStringLiteral("/native-result")));
        QVERIFY(first.state() == QProcess::Running);
        QProcess second;
        run(second);
        QTRY_COMPARE(second.state(), QProcess::NotRunning);
        QCOMPARE(second.exitCode(), EXIT_FAILURE);
        QVERIFY(second.readAllStandardError().contains("already owns"));
        first.kill();
        QVERIFY(first.waitForFinished(1000));
        QProcess third;
        run(third);
        QTRY_COMPARE(third.state(), QProcess::NotRunning);
        QCOMPARE(third.exitCode(), EXIT_SUCCESS);
    }
    void processRuntimeSymlinkRejected()
    {
        services_.config.enabled = true;
        QVERIFY(QDir().mkdir(root_ + QStringLiteral("/foreign")));
        QVERIFY(QFile::link(root_ + QStringLiteral("/foreign"), root_ + QStringLiteral("/hyprshelld-idle")));
        QProcess process;
        run(process);
        QTRY_COMPARE(process.state(), QProcess::NotRunning);
        QCOMPARE(process.exitCode(), EXIT_FAILURE);
        QVERIFY(QDir(root_ + QStringLiteral("/foreign")).entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty());
    }
    void processOutputSymlinkRejected_data()
    {
        QTest::addColumn<QString>("name");
        QTest::newRow("native-configuration") << QStringLiteral("hypridle.conf");
        QTest::newRow("preferences-observation") << QStringLiteral("preferences.json");
    }
    void processOutputSymlinkRejected()
    {
        QFETCH(QString, name);
        services_.config.enabled = true;
        QVERIFY(QDir().mkdir(root_ + QStringLiteral("/hyprshelld-idle")));
        QVERIFY(QFile::setPermissions(root_ + QStringLiteral("/hyprshelld-idle"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(write(root_ + QStringLiteral("/unrelated"), "preserve unrelated content\n"));
        QVERIFY(QFile::link(root_ + QStringLiteral("/unrelated"), root_ + QStringLiteral("/hyprshelld-idle/") + name));
        QProcess process;
        run(process);
        QTRY_COMPARE(process.state(), QProcess::NotRunning);
        QCOMPARE(read(root_ + QStringLiteral("/unrelated")), QByteArray("preserve unrelated content\n"));
        QCOMPARE(process.exitCode(), EXIT_FAILURE);
    }
    void cleanupTestCase()
    {
        bus_.unregisterService(QStringLiteral("org.freedesktop.ScreenSaver"));
        for (const auto &name : {"org.hyprshelld.Config1", "org.freedesktop.systemd1", "org.hyprshelld.Coordinator1"})
            bus_.unregisterService(QString::fromLatin1(name));
    }
private:
    QString state(const IdleLockController &controller) const
    {
        return QJsonDocument::fromJson(controller.snapshotJson().toUtf8()).object().value(QStringLiteral("status")).toString();
    }
    void receipt(uint pid, const IdleLockConfig &config)
    {
        QVERIFY(QDir().mkdir(root_ + QStringLiteral("/hyprshelld-idle")));
        QVERIFY(QFile::setPermissions(root_ + QStringLiteral("/hyprshelld-idle"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(write(root_ + QStringLiteral("/hyprshelld-idle/preferences.json"),
            QJsonDocument(QJsonObject{{QStringLiteral("pid"), QString::number(pid)},
                {QStringLiteral("preferences"), idleLockConfigToObject(config)}}).toJson(QJsonDocument::Compact)));
    }
    void run(QProcess &process, bool holdNative = false)
    {
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), root_);
        environment.insert(QStringLiteral("HSD_IDLE_FIXTURE_ROOT"), root_);
        environment.insert(QStringLiteral("HSD_IDLE_FIXTURE_HOLD"), holdNative ? QStringLiteral("1") : QStringLiteral("0"));
        process.setProcessEnvironment(environment);
        process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--process-fixture")});
    }
    QDBusConnection bus_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("idle-server"));
    QDBusConnection client_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("idle-client"));
    FakeServices services_;
    std::unique_ptr<QTemporaryDir> directory_;
    QString root_;
};

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const auto arguments = application.arguments();
    const auto root = qEnvironmentVariable("HSD_IDLE_FIXTURE_ROOT");
    if (arguments.size() == 2 && arguments[1] == u"--process-fixture") {
        return runIdleProcess({QCoreApplication::applicationFilePath(), QStringLiteral("/usr/bin/hyprshelld-lock"), root + QStringLiteral("/proc")}, QDBusConnection::sessionBus());
    }
    if (arguments.size() == 3 && arguments[1] == u"-c") {
        if (!write(root + QStringLiteral("/native-result"), read(arguments[2])))
            return EXIT_FAILURE;
        if (qEnvironmentVariable("HSD_IDLE_FIXTURE_HOLD") == u"1") {
            QTimer::singleShot(10000, &application, &QCoreApplication::quit);
            return application.exec();
        }
        return EXIT_SUCCESS;
    }
    IdleLockTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "idle_lock_test.moc"
