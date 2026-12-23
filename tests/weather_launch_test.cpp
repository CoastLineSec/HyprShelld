#include "application/first_party_application_gate.h"
#include "weatherd/protocol.h"
#include "clockd/protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;

namespace {
const bool testingClock = qEnvironmentVariableIsSet("CLOCK_EXECUTABLE");
const bool testingCalculator = qEnvironmentVariableIsSet("CALCULATOR_EXECUTABLE");
const auto &appInfo = firstPartyApplicationDescriptor(
    testingCalculator ? FirstPartyApplication::Calculatord :
    testingClock ? FirstPartyApplication::Clock : FirstPartyApplication::Weather);
constexpr auto configPath = "/org/hyprshelld/Config1/Components";
constexpr auto managerPath = "/org/hyprshelld/ComponentManager1";

class Desktop final : public QDBusVirtualObject {
public:
    QJsonObject defaults;
    QByteArray schema;
    bool enabled = true;
    int catalogReads = 0;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        const auto reply = [&](const QVariantList &args) { return bus.send(call.createReply(args)); };
        const QString digest(64, u'a');
        const auto revision = QVariant::fromValue<qulonglong>(0);
        const auto id = QString::fromLatin1(appInfo.componentId);
        auto components = defaults.value("components").toObject();
        auto entry = components.value(id).toObject();
        if (call.path() == configPath && call.member() == "GetAll")
            return reply({QVariantMap{{"Available", true}, {"CatalogAvailable", true},
                {"CatalogDigest", digest}, {"Revision", revision}, {"LoadState", "normal"}}});
        if (call.path() == configPath && call.member() == "GetSnapshot") {
            entry.insert("enabled", enabled);
            components.insert(id, entry);
            auto snapshot = defaults;
            snapshot.insert("components", components);
            return reply({QJsonDocument(snapshot).toJson(QJsonDocument::Compact), revision, digest});
        }
        if (call.path() == managerPath && call.member() == "GetComponent"
            && call.arguments() == QVariantList{id, digest}) {
            ++catalogReads;
            return reply({quint32(1), "shell-application", "0.1.0", appInfo.displayName, appInfo.displayName,
                QStringList{"CoastLineSec"}, QStringList{}, QStringList{}, "LicenseRef-HyprShelld",
                QString(), QString(), QString(), "1.0", "process-v1", QString(),
                appInfo.entrypoint, QStringList{"--run-service"}, schema, QStringList{},
                QStringList{}, QStringList{}, QStringList{}, entry.value("packageDigest").toString(),
                "system", false});
        }
        return false;
    }
};

QDBusMessage windowCall(const QString &method)
{
    return QDBusMessage::createMethodCall(appInfo.bus, appInfo.path, appInfo.bus, method);
}
} // namespace

class ApplicationLaunchTest final : public QObject {
    Q_OBJECT
    const QString app = qEnvironmentVariable(testingCalculator ? "CALCULATOR_EXECUTABLE" : testingClock ? "CLOCK_EXECUTABLE" : "WEATHER_EXECUTABLE");
    const QString daemon = qEnvironmentVariable(testingClock ? "CLOCKD_EXECUTABLE" : "WEATHERD_EXECUTABLE");
    QTemporaryDir home;
    QProcessEnvironment env;
    QDBusConnection bus = QDBusConnection::sessionBus();
    Desktop desktop;

    void start(QProcess &child, const QString &program, const QStringList &args = {})
    {
        child.setWorkingDirectory(home.path());
        child.setProcessEnvironment(env);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(program, args);
        QVERIFY2(child.waitForStarted(2000), qPrintable(child.errorString()));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid());
        QVERIFY(QFileInfo(app).isExecutable() && (testingCalculator || QFileInfo(daemon).isExecutable()));
        const auto address = qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS");
        QVERIFY(!address.isEmpty() && bus.isConnected());
        // The test bus has no service activation. Keep system state observers
        // on it too, so no host network, location or power services are used.
        env.insert("DBUS_SESSION_BUS_ADDRESS", address);
        env.insert("DBUS_SYSTEM_BUS_ADDRESS", address);
        for (const auto *name : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME",
                                 "XDG_CACHE_HOME", "XDG_RUNTIME_DIR"})
            env.insert(name, home.path());
        env.insert("QT_QPA_PLATFORM", "offscreen");
        env.insert("QT_QPA_PLATFORMTHEME", "generic");
        env.insert("QT_QUICK_BACKEND", "software");
        env.insert("GSETTINGS_BACKEND", "memory");

        QFile defaults(QStringLiteral(WEATHER_SOURCE_DIRECTORY "/data/defaults/components.json"));
        QVERIFY(defaults.open(QIODevice::ReadOnly));
        desktop.defaults = QJsonDocument::fromJson(defaults.readAll()).object();
        QVERIFY(desktop.defaults.value("components").toObject().contains(appInfo.componentId));
        QFile schema(QStringLiteral(WEATHER_SOURCE_DIRECTORY
            "/data/components/") + appInfo.componentId + "/settings.schema.json");
        QVERIFY(schema.open(QIODevice::ReadOnly));
        desktop.schema = schema.readAll();
        QVERIFY(bus.registerVirtualObject(configPath, &desktop));
        QVERIFY(bus.registerVirtualObject(managerPath, &desktop));
        QVERIFY(bus.registerService("org.hyprshelld.Config1"));
        QVERIFY(bus.registerService("org.hyprshelld.ComponentManager1"));
    }

    void disabled()
    {
        desktop.enabled = false;
        for (const auto *arg : {"--settings", "--run-service"}) {
            if ((testingClock || testingCalculator) && QByteArrayView(arg) == "--settings") continue;
            const int before = desktop.catalogReads;
            QProcess child;
            start(child, app, {arg});
            QTRY_COMPARE_WITH_TIMEOUT(child.state(), QProcess::NotRunning, 6000);
            QVERIFY(desktop.catalogReads > before);
            QCOMPARE(child.exitStatus(), QProcess::NormalExit);
            QCOMPARE(child.exitCode(), 1);
        }
        QVERIFY(!bus.interface()->isServiceRegistered(appInfo.bus).value());
    }

private:
    void verifyEngine(QProcess &service, const QDBusConnection &outsider)
    {
        const int before = desktop.catalogReads;
        start(service, daemon);
        const auto *name = testingClock ? Clock::busName : Weather::busName;
        const auto *path = testingClock ? Clock::busPath : Weather::busPath;
        QTRY_VERIFY_WITH_TIMEOUT(bus.interface()->isServiceRegistered(name).value()
            && desktop.catalogReads > before, 6000);
        for (const auto *action : {"read", testingClock ? "start" : "clearCache", "cached"}) {
            auto request = QDBusMessage::createMethodCall(name, path, name, "Request");
            request << Weather::encode({{"action", action}});
            const QDBusReply<QByteArray> reply = outsider.call(request, QDBus::Block, 1000);
            QVERIFY2(reply.isValid(), qPrintable(reply.error().message()));
            QVERIFY(reply.value().isEmpty());
        }
    }

private slots:
    void isolatedLaunch()
    {
        desktop.enabled = true;
        const auto outsider = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "outside");
        QVERIFY(outsider.isConnected());
        QProcess service;
        if (!testingCalculator)
            verifyEngine(service, outsider);
        QProcess window;
        start(window, app, {"--run-service"});
        // Registration precedes QML loading. Only a constructed application
        // window can accept Config1's prepare.
        const auto prepare = windowCall("PrepareDisable");
        bool ready = false;
        QTRY_VERIFY_WITH_TIMEOUT(window.state() == QProcess::NotRunning
            || (ready = QDBusReply<bool>(bus.call(prepare, QDBus::Block, 1000)).value()), 8000);
        QVERIFY2(ready, window.readAll().constData());
        QCOMPARE(bus.call(windowCall("CancelDisable")).type(), QDBusMessage::ReplyMessage);
        const QDBusReply<bool> denied = outsider.call(prepare, QDBus::Block, 1000);
        QVERIFY(denied.isValid() && !denied.value());
        QDBusConnection::disconnectFromBus("outside");

        desktop.enabled = false;
        QCOMPARE(bus.call(windowCall("Activate")).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE_WITH_TIMEOUT(window.state(), QProcess::NotRunning, 6000);
        const auto output = window.readAll();
        QVERIFY2(!output.contains("QQmlApplicationEngine") && !output.contains(".qml:"), output.constData());
        QCOMPARE(window.exitStatus(), QProcess::NormalExit);
        QCOMPARE(window.exitCode(), 0);
        if (testingCalculator)
            return;
        QCOMPARE(service.state(), QProcess::Running);
        service.terminate();
        QVERIFY(service.waitForFinished(3000));
    }
};

QTEST_GUILESS_MAIN(ApplicationLaunchTest)
#include "weather_launch_test.moc"
