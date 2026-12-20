#include "application/first_party_application_gate.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;

namespace {
constexpr auto configPath = "/org/hyprshelld/Config1/Components";
constexpr auto managerPath = "/org/hyprshelld/ComponentManager1";

// Serve the installed component contract on the private bus. A substitute
// window may accept activation, but must never receive the document path.
class Desktop final : public QDBusVirtualObject {
public:
    QJsonObject defaults;
    QByteArray schema;
    bool enabled = true;
    int activations = 0;
    int opens = 0;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        const auto reply = [&](const QVariantList &args) {
            return bus.send(call.createReply(args));
        };
        const QString digest(64, u'a');
        const auto revision = QVariant::fromValue<qulonglong>(0);
        const auto id = QString::fromLatin1(notepaddId);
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
            return reply({quint32(1), "shell-application", "0.1.0", "Notepadd", "Text editor",
                QStringList{"CoastLineSec"}, QStringList{}, QStringList{}, "LicenseRef-HyprShelld",
                QString(), QString(), QString(), "1.0", "process-v1", QString(),
                "hyprshelld-notepadd", QStringList{"--run-service"}, schema, QStringList{},
                QStringList{}, QStringList{}, QStringList{}, entry.value("packageDigest").toString(),
                "system", false});
        }
        if (call.path() == notepaddPath && call.member() == "Activate") {
            ++activations;
            return reply({});
        }
        if (call.path() == notepaddPath && (call.member() == "OpenFile" || call.member() == "OpenScratchPad")) {
            ++opens;
            return reply({true});
        }
        return false;
    }
};
} // namespace

class NotepaddLaunchTest final : public QObject {
    Q_OBJECT
    const QString program = qEnvironmentVariable("NOTEPADD_TEST_SERVICE");
    QTemporaryDir home;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QDBusConnection bus = QDBusConnection::sessionBus();
    Desktop desktop;
    QString sample;

    void launch(const QStringList &args, int expected)
    {
        QProcess process;
        process.setProcessEnvironment(env);
        process.setWorkingDirectory(home.path());
        process.start(program, args);
        QVERIFY(process.waitForStarted(2000));
        QTRY_COMPARE_WITH_TIMEOUT(process.state(), QProcess::NotRunning, 6000);
        const auto output = process.readAllStandardOutput() + process.readAllStandardError();
        QVERIFY(!output.contains("Private") && !output.contains("sample contents"));
        QCOMPARE(process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(process.exitCode(), expected);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home.isValid() && QFileInfo(program).isExecutable());
        for (const auto *name : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME",
                                 "XDG_CACHE_HOME", "XDG_RUNTIME_DIR"})
            env.insert(name, home.path());
        env.insert("QT_QPA_PLATFORM", "offscreen");
        env.insert("QT_QPA_PLATFORMTHEME", "generic");
        env.insert("QT_QUICK_BACKEND", "software");
        env.insert("GSETTINGS_BACKEND", "memory");
        sample = home.filePath("Private #100%.txt");
        QFile file(sample);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        QCOMPARE(file.write("sample contents"), 15);
        file.close();
        QFile defaults(QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE));
        QVERIFY(defaults.open(QIODevice::ReadOnly));
        desktop.defaults = QJsonDocument::fromJson(defaults.readAll()).object();
        QVERIFY(desktop.defaults.value("components").toObject().contains(notepaddId));
        QFile schema(QFileInfo(defaults).dir().filePath(
            "../components/io.github.coastlinesec.hyprshelld.notepadd/settings.schema.json"));
        QVERIFY(schema.open(QIODevice::ReadOnly));
        desktop.schema = schema.readAll();
        QVERIFY(bus.isConnected() && !bus.interface()->isServiceRegistered(notepaddBus).value());
        QVERIFY(bus.registerVirtualObject(configPath, &desktop));
        QVERIFY(bus.registerVirtualObject(managerPath, &desktop));
        QVERIFY(bus.registerService("org.hyprshelld.Config1"));
        QVERIFY(bus.registerService("org.hyprshelld.ComponentManager1"));
    }

    void launchGate()
    {
        QVERIFY(bus.registerVirtualObject(notepaddPath, &desktop));
        QVERIFY(bus.registerService(notepaddBus));
        launch({"--help"}, 0);
        launch({"--", sample, sample}, 2);
        launch({"--", "smb://example.invalid/Private.txt"}, 2);
        launch({"--run-service", sample}, 2);
        launch({"--scratch-pad", sample}, 2);
        launch({"--save-scratch-pad", sample}, 2);
        QCOMPARE(desktop.activations, 0);
        desktop.enabled = false;
        launch({"--", sample}, 1);
        launch({"--scratch-pad"}, 1);
        launch({"--save-scratch-pad"}, 1);
        QCOMPARE(desktop.activations, 0);
        desktop.enabled = true;
        launch({"--"}, 0);
        QCOMPARE(desktop.activations, 1);
        launch({"--", sample}, 1);
        QCOMPARE(desktop.activations, 2);
        launch({"--scratch-pad"}, 1);
        launch({"--save-scratch-pad"}, 1);
        QCOMPARE(desktop.activations, 4);
        QCOMPARE(desktop.opens, 0);
        QVERIFY(bus.unregisterService(notepaddBus));
        bus.unregisterObject(notepaddPath);
    }

    void receiverGate()
    {
        QProcess service;
        service.setProcessEnvironment(env);
        service.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        service.start(program, {"--run-service"});
        QVERIFY(service.waitForStarted(2000));
        QTRY_VERIFY_WITH_TIMEOUT(bus.interface()->isServiceRegistered(notepaddBus).value(), 5000);
        auto prepare = QDBusMessage::createMethodCall(notepaddBus, notepaddPath, notepaddBus,
                                                       "PrepareDisable");
        // Config1's successful prepare proves the window has loaded. A caller
        // without the installed launcher identity still cannot inject a file.
        QTRY_VERIFY_WITH_TIMEOUT(QDBusReply<bool>(bus.call(prepare, QDBus::Block, 1000)).value(), 6000);
        const auto cancel = QDBusMessage::createMethodCall(notepaddBus, notepaddPath, notepaddBus,
                                                            "CancelDisable");
        QCOMPARE(bus.call(cancel, QDBus::Block, 1000).type(), QDBusMessage::ReplyMessage);
        auto open = QDBusMessage::createMethodCall(notepaddBus, notepaddPath, notepaddBus, "OpenFile");
        open << sample;
        const auto outsider = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "outside");
        QVERIFY(outsider.isConnected());
        const QDBusReply<bool> reply = outsider.call(open, QDBus::Block, 2000);
        QVERIFY2(reply.isValid(), qPrintable(reply.error().message()));
        QVERIFY(!reply.value());
        auto scratch = QDBusMessage::createMethodCall(notepaddBus, notepaddPath, notepaddBus, "OpenScratchPad");
        scratch << true;
        const QDBusReply<bool> padReply = outsider.call(scratch, QDBus::Block, 2000);
        QVERIFY(padReply.isValid() && !padReply.value());
        const QDBusReply<bool> unauthorized = outsider.call(prepare, QDBus::Block, 1000);
        QVERIFY(unauthorized.isValid() && !unauthorized.value());
        QDBusConnection::disconnectFromBus("outside");

        desktop.enabled = false;
        const auto activate = QDBusMessage::createMethodCall(notepaddBus, notepaddPath, notepaddBus, "Activate");
        QCOMPARE(bus.call(activate, QDBus::Block, 1000).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE_WITH_TIMEOUT(service.state(), QProcess::NotRunning, 6000);
        QCOMPARE(service.exitStatus(), QProcess::NormalExit);
        QCOMPARE(service.exitCode(), 0);
    }
};

QTEST_GUILESS_MAIN(NotepaddLaunchTest)
#include "notepadd_launch_test.moc"
