#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const QString powerName = QStringLiteral("org.freedesktop.UPower");
const QString devicePath = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
const QString deviceInterface = QStringLiteral("org.freedesktop.UPower.Device");
const QString configName = QStringLiteral("org.hyprshelld.Config1");
const QString shellName = QStringLiteral("org.hyprshelld.Notifications1");
const QString notifyName = QStringLiteral("org.freedesktop.Notifications");
const QString notifyPath = QStringLiteral("/org/freedesktop/Notifications");

class Device final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.UPower.Device")
    Q_PROPERTY(bool IsPresent READ present)
    Q_PROPERTY(uint Type READ type)
    Q_PROPERTY(uint State MEMBER state)
    Q_PROPERTY(uint WarningLevel READ warningLevel)
    Q_PROPERTY(double Percentage MEMBER percentage)
public:
    bool present() const { return true; }
    uint type() const { return 2; }
    uint state = 2;
    uint warning = 1;
    uint warningLevel() { ++readCount; return warning; }
    int readCount = 0;
    double percentage = 80;

    bool report(const QDBusConnection &bus, uint newState, uint newWarning, double newPercentage)
    {
        state = newState;
        warning = newWarning;
        percentage = newPercentage;
        auto update = QDBusMessage::createSignal(devicePath, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        update << deviceInterface << QVariantMap{{"State", state}, {"WarningLevel", warning},
                                                 {"Percentage", percentage}} << QStringList{};
        return bus.send(update);
    }
};

class Notifications final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    QList<QVariant> urgencies;
public slots:
    uint Notify(const QString &, uint, const QString &, const QString &, const QString &,
                const QStringList &, const QVariantMap &hints, int)
    {
        urgencies.append(hints.value("urgency"));
        return urgencies.size();
    }
    void CloseNotification(uint) {}
};

class Manager final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.systemd1.Manager")
public:
    QStringList requested;
public slots:
    QDBusObjectPath StartUnit(const QString &unit, const QString &mode)
    {
        requested << unit + "/" + mode;
        return QDBusObjectPath("/job/1");
    }
};

void stop(QProcess &process)
{
    if (process.state() == QProcess::NotRunning)
        return;
    process.terminate();
    if (!process.waitForFinished(3000)) {
        process.kill();
        process.waitForFinished();
    }
}
}

class BatteryWarningsDbusTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        privateBroker.start("dbus-daemon", {"--nofork", "--print-address=1",
            "--config-file=" + qEnvironmentVariable("HYPRSHELLD_TEST_BUS_CONFIG")});
        QVERIFY(privateBroker.waitForStarted());
        QVERIFY(privateBroker.canReadLine() || privateBroker.waitForReadyRead(3000));
        privateAddress = QString::fromUtf8(privateBroker.readLine()).trimmed();
        QVERIFY(privateAddress.startsWith("unix:"));
        privateBus = QDBusConnection::connectToBus(privateAddress, "private-battery-notifications");
        QVERIFY(privateBus.registerObject(notifyPath, &isolated, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerObject(notifyPath, &desktop, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService(notifyName));
        QVERIFY(bus.registerObject("/org/freedesktop/systemd1", &manager, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService("org.freedesktop.systemd1"));
        QVERIFY(bus.registerObject(devicePath, &device, QDBusConnection::ExportAllProperties));
        QVERIFY(bus.registerService(powerName));
    }

    void cleanup()
    {
        stop(configd);
        privateBus.unregisterService(notifyName);
        bus.unregisterService(shellName);
        QVERIFY(bus.registerService(notifyName));
        manager.requested.clear();
        desktop.urgencies.clear();
        isolated.urgencies.clear();
        QVERIFY(device.report(bus, 2, 1, 80));
    }

    void sessionDeliveryAndRecovery()
    {
        QTemporaryDir home(temp.filePath("desktop-XXXXXX"));
        QVERIFY(home.isValid());
        QVERIFY(start(home.path()));
        QVERIFY(device.report(bus, 2, 3, 18));
        QTRY_COMPARE(desktop.urgencies.size(), 1);
        QCOMPARE(desktop.urgencies.first().metaType(), QMetaType::fromType<uchar>());
        QCOMPARE(desktop.urgencies.first().toUInt(), 1U);
        QVERIFY(device.report(bus, 2, 3, 17));
        QVERIFY(device.report(bus, 2, 1, 19));
        QVERIFY(device.report(bus, 2, 3, 16));
        QTest::qWait(120);
        QCOMPARE(desktop.urgencies.size(), 1);

        stop(configd);
        const auto reads = device.readCount;
        QVERIFY(start(home.path()));
        QTRY_VERIFY(device.readCount > reads);
        QTest::qWait(120);
        QCOMPARE(desktop.urgencies.size(), 1);
        QVERIFY(device.report(bus, 2, 4, 5));
        QTRY_COMPARE(desktop.urgencies.size(), 2);
        QCOMPARE(desktop.urgencies.last().toUInt(), 2U);
        QVERIFY(device.report(bus, 2, 5, 2));
        QVERIFY(bus.unregisterService(powerName));
        QVERIFY(bus.registerService(powerName));
        QTest::qWait(150);
        QCOMPARE(desktop.urgencies.size(), 2);

        QVERIFY(device.report(bus, 1, 1, 40));
        QTest::qWait(100);
        QVERIFY(device.report(bus, 2, 3, 18));
        QTRY_COMPARE(desktop.urgencies.size(), 3);
        QCOMPARE(desktop.urgencies.last().toUInt(), 1U);
    }

    void emptyOverrideUsesDesktop()
    {
        QTemporaryDir home(temp.filePath("empty-XXXXXX"));
        QVERIFY(home.isValid());
        QVERIFY(start(home.path(), QStringLiteral("")));
        QVERIFY(device.report(bus, 2, 4, 5));
        QTRY_COMPARE_WITH_TIMEOUT(desktop.urgencies.size(), 1, 1500);
        QCOMPARE(desktop.urgencies.first().toUInt(), 2U);
    }

    void startsOnlyPrivateServiceAndChecksItsOwner()
    {
        QTemporaryDir home(temp.filePath("missing-XXXXXX"));
        QVERIFY(home.isValid());
        QVERIFY(bus.unregisterService(notifyName));
        QVERIFY(start(home.path()));
        QVERIFY(device.report(bus, 2, 3, 18));
        QTRY_VERIFY_WITH_TIMEOUT(manager.requested.contains("hyprshelld-notificationd.service/fail"), 1500);
        // This fixture can own the name but is neither the installed helper nor its unit.
        QVERIFY(bus.registerService(shellName));
        QTest::qWait(150);
        QVERIFY(desktop.urgencies.isEmpty());
        QVERIFY(bus.registerService(notifyName));
        QTRY_COMPARE_WITH_TIMEOUT(desktop.urgencies.size(), 1, 1500);
        QCOMPARE(desktop.urgencies.first().toUInt(), 1U);
    }

    void selectedProviderAndOptOut()
    {
        QTemporaryDir home(temp.filePath("private-XXXXXX"));
        QVERIFY(home.isValid());
        QVERIFY(start(home.path(), privateAddress));
        QVERIFY(device.report(bus, 2, 4, 5));
        QTest::qWait(150);
        QVERIFY(desktop.urgencies.isEmpty());
        QVERIFY(!manager.requested.contains("hyprshelld-notificationd.service/fail"));
        QVERIFY(privateBus.registerService(notifyName));
        QTRY_COMPARE(isolated.urgencies.size(), 1);
        QCOMPARE(isolated.urgencies.first().toUInt(), 2U);
        QVERIFY(setWarnings(false));
        QVERIFY(device.report(bus, 1, 1, 40));
        stop(configd);
        QVERIFY(start(home.path(), privateAddress));
        QVERIFY(device.report(bus, 2, 3, 15));
        QTest::qWait(150);
        QCOMPARE(isolated.urgencies.size(), 1);
        QVERIFY(desktop.urgencies.isEmpty());
        QVERIFY(device.report(bus, 1, 1, 45));
        QVERIFY(setWarnings(true));
        QTest::qWait(150);
        QVERIFY(device.report(bus, 2, 3, 15));
        QTRY_COMPARE(isolated.urgencies.size(), 2);
        QVERIFY(desktop.urgencies.isEmpty());
    }

    void cleanupTestCase() { stop(privateBroker); }

private:
    bool setWarnings(bool enabled)
    {
        auto call = QDBusMessage::createMethodCall(configName, "/org/hyprshelld/Config1",
                                                  configName, "SetBatteryWarningsEnabled");
        call << enabled;
        return bus.call(call, QDBus::Block, 2000).type() == QDBusMessage::ReplyMessage;
    }

    bool start(const QString &home, const QString &address = {})
    {
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("HOME", home);
        env.insert("XDG_RUNTIME_DIR", home);
        env.insert("XDG_CONFIG_HOME", home + "/config");
        env.insert("XDG_DATA_HOME", home + "/data");
        env.insert("XDG_STATE_HOME", home + "/state");
        env.insert("XDG_CACHE_HOME", home + "/cache");
        env.insert("DBUS_SYSTEM_BUS_ADDRESS", env.value("DBUS_SESSION_BUS_ADDRESS"));
        if (address.isNull())
            env.remove("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS");
        else
            env.insert("HYPRSHELLD_NOTIFICATION_BUS_ADDRESS", address);
        configd.setProcessEnvironment(env);
        configd.start(qEnvironmentVariable("HYPRSHELLD_CONFIGD_EXECUTABLE"), {});
        return configd.waitForStarted(3000) && QTest::qWaitFor([&] {
            return bus.interface()->isServiceRegistered(configName).value();
        }, 3000);
    }

    QTemporaryDir temp;
    QProcess configd, privateBroker;
    Device device;
    Manager manager;
    Notifications desktop, isolated;
    QString privateAddress;
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusConnection privateBus{"disconnected"};
};

QTEST_GUILESS_MAIN(BatteryWarningsDbusTest)
#include "battery_warnings_dbus_test.moc"
