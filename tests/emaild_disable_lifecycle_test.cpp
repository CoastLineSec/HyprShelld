#include "component_config_service.h"
#include "component_config_test_fixture.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <QtTest>

using namespace HyprShelld;

namespace {

const QString configBus = QStringLiteral("org.hyprshelld.Config1");
const QString configPath =
    QStringLiteral("/org/hyprshelld/Config1/Components");
const QString configInterface =
    QStringLiteral("org.hyprshelld.ComponentConfig1");
const QString fixtureBus =
    QStringLiteral("org.example.EmaildLifecycleFixture");
const QString endpointControlBus =
    QStringLiteral("org.example.EmaildLifecycleEndpoints");
const QString testInterface =
    QStringLiteral("org.example.EmaildLifecycleTest");
const QString managerBus = QStringLiteral("org.hyprshelld.ComponentManager1");
const QString managerPath = QStringLiteral("/org/hyprshelld/ComponentManager1");
const QString emailUiBus = QStringLiteral("org.hyprshelld.EmailApp1");
const QString emailUiPath = QStringLiteral("/org/hyprshelld/EmailApp1");
const QString emailEngineBus = QStringLiteral("org.hyprshelld.Email1");
const QString emailEnginePath = QStringLiteral("/org/hyprshelld/Email1");
const QString emailComponentId =
    QString::fromLatin1(Components::emaildComponentId);
const QString activationFailureSentinel =
    QStringLiteral(HYPRSHELLD_EMAILD_ACTIVATION_FAILURE_SENTINEL);

Components::ConfigurationCatalog catalog()
{
    return Tests::configurationCatalog(
        QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE),
        QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE)
    );
}

QDBusMessage call(
    const QString &service,
    const QString &path,
    const QString &interface,
    const QString &method,
    const QVariantList &arguments = {}
)
{
    auto message = QDBusMessage::createMethodCall(
        service, path, interface, method
    );
    message.setArguments(arguments);
    return QDBusConnection::sessionBus().call(
        message, QDBus::Block, 10000
    );
}

QDBusMessage fixtureControl(
    const QString &method,
    const QVariantList &arguments = {}
)
{
    return call(
        fixtureBus,
        QStringLiteral("/test"),
        testInterface,
        method,
        arguments
    );
}

QDBusMessage endpointControl(
    const QString &method,
    const QVariantList &arguments = {}
)
{
    return call(
        endpointControlBus,
        QStringLiteral("/test"),
        testInterface,
        method,
        arguments
    );
}

bool affirmative(const QDBusMessage &message)
{
    return message.type() == QDBusMessage::ReplyMessage
        && message.arguments().size() == 1
        && message.arguments().first().metaType().id() == QMetaType::Bool
        && message.arguments().first().toBool();
}

class ConfigFixture final : public QDBusVirtualObject {
public:
    bool writeFailure = false;

    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(
        const QDBusMessage &message,
        const QDBusConnection &connection
    ) override
    {
        if (message.path() == managerPath && message.member() == QStringLiteral("GetComponent")) {
            const auto current = catalog();
            if (message.arguments() != QVariantList{emailComponentId, current.digest})
                return false;
            const auto schema = Tests::readBytes(
                QDir(QFileInfo(QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE)).absolutePath())
                    .filePath(QStringLiteral("../io.github.coastlinesec.hyprshelld.emaild/settings.schema.json")));
            return connection.send(message.createReply(QVariantList{
                quint32(1), QStringLiteral("shell-application"), QStringLiteral("0.1.0"),
                QStringLiteral("Emaild"), QStringLiteral("Email"), QStringList{QStringLiteral("CoastLineSec")},
                QStringList{QString()}, QStringList{QString()}, QStringLiteral("LicenseRef-HyprShelld"),
                QString(), QString(), QString(), QStringLiteral("1.0"), QStringLiteral("process-v1"),
                QString(), QStringLiteral("hyprshelld-email"), QStringList{QStringLiteral("--run-service")},
                schema, QStringList(), QStringList(), QStringList(), QStringList(),
                current.entries.value(emailComponentId).packageDigest, QStringLiteral("system"), false,
            }));
        }
        if (message.path() != QStringLiteral("/test")) {
            return false;
        }
        const auto answer = [&](const QVariantList &values = {}) {
            return connection.send(message.createReply(values));
        };
        if (message.member() == QStringLiteral("Ready")) {
            return answer({true});
        }
        if (message.member() == QStringLiteral("FailWrites")) {
            writeFailure = message.arguments().value(0).toBool();
            return answer();
        }
        if (message.member() == QStringLiteral("Quit")) {
            QTimer::singleShot(
                0, QCoreApplication::instance(), &QCoreApplication::quit
            );
            return answer();
        }
        return false;
    }
};

class EndpointFixture final : public QDBusVirtualObject {
public:
    int mutation = 0;
    int uiPrepareCalls = 0;
    int enginePrepareCalls = 0;
    int uiCancelCalls = 0;
    int engineCancelCalls = 0;
    QString requestId;
    qulonglong componentGeneration = 0;
    bool cancelMatched = false;
    int snapshotCalls = 0;

    QString introspect(const QString &) const override { return {}; }

    QVariantMap prepareAck() const
    {
        QVariantMap ack{
            {QStringLiteral("version"), quint32(1)},
            {QStringLiteral("requestId"), requestId},
            {QStringLiteral("componentGeneration"),
             QVariant::fromValue<qulonglong>(componentGeneration)},
            {QStringLiteral("state"), QStringLiteral("prepared")},
            {QStringLiteral("safeToDisable"), true},
            {QStringLiteral("draftsRetained"), true},
            {QStringLiteral("outboxRetained"), true},
            {QStringLiteral("unknownSubmissionCount"),
             QVariant::fromValue<qulonglong>(0)},
        };
        switch (mutation) {
        case 1:
            ack[QStringLiteral("version")] = 1;
            break;
        case 2:
            ack[QStringLiteral("requestId")] = QStringLiteral("different");
            break;
        case 3:
            ack[QStringLiteral("componentGeneration")] =
                QVariant::fromValue<qulonglong>(componentGeneration + 1);
            break;
        case 4:
            ack.remove(QStringLiteral("state"));
            break;
        case 5:
            ack[QStringLiteral("safeToDisable")] = false;
            break;
        case 6:
            ack[QStringLiteral("draftsRetained")] = false;
            break;
        case 7:
            ack[QStringLiteral("outboxRetained")] = false;
            break;
        case 8:
            ack[QStringLiteral("unknownSubmissionCount")] =
                QVariant::fromValue<qulonglong>(1);
            break;
        case 9:
            ack.insert(QStringLiteral("unexpected"), true);
            break;
        default:
            break;
        }
        return ack;
    }

    QVariantMap stats() const
    {
        return {
            {QStringLiteral("snapshotCalls"), snapshotCalls},
            {QStringLiteral("uiPrepareCalls"), uiPrepareCalls},
            {QStringLiteral("enginePrepareCalls"), enginePrepareCalls},
            {QStringLiteral("uiCancelCalls"), uiCancelCalls},
            {QStringLiteral("engineCancelCalls"), engineCancelCalls},
            {QStringLiteral("requestId"), requestId},
            {QStringLiteral("componentGeneration"),
             QVariant::fromValue<qulonglong>(componentGeneration)},
            {QStringLiteral("cancelMatched"), cancelMatched},
        };
    }

    bool handleMessage(
        const QDBusMessage &message,
        const QDBusConnection &connection
    ) override
    {
        const auto answer = [&](const QVariantList &values = {}) {
            return connection.send(message.createReply(values));
        };
        if (message.path() == emailUiPath && message.member() == QStringLiteral("Activate"))
            return answer();
        if (message.path() == emailEnginePath && message.member() == QStringLiteral("GetSnapshot")) {
            ++snapshotCalls;
            // Leave a status read in flight while Config1 publishes the disabled state.
            if (mutation == 11 && enginePrepareCalls > 0) {
                QTimer::singleShot(750, this, [message, connection] {
                    connection.send(message.createReply(QVariantMap{}));
                });
                return true;
            }
            return answer({QVariantMap{}});
        }
        if (message.path() == emailUiPath
            && message.member() == QStringLiteral("PrepareDisable")) {
            ++uiPrepareCalls;
            return answer({true});
        }
        if (message.path() == emailUiPath
            && message.member() == QStringLiteral("CancelDisable")) {
            ++uiCancelCalls;
            return answer();
        }
        if (message.path() == emailEnginePath
            && message.member() == QStringLiteral("PrepareDisable")) {
            ++enginePrepareCalls;
            requestId = message.arguments().value(0).toString();
            componentGeneration =
                message.arguments().value(1).toULongLong();
            if (mutation == 10) {
                QDBusConnection::sessionBus().unregisterService(
                    emailEngineBus
                );
            }
            // The UI already accepted PrepareDisable. A concurrent status change
            // can make it busy again before the component change is published.
            if (mutation == 11) {
                auto changed = QDBusMessage::createSignal(emailEnginePath, emailEngineBus,
                    QStringLiteral("SnapshotChanged"));
                changed << QVariant::fromValue<qulonglong>(2);
                connection.send(changed);
            }
            return answer({prepareAck()});
        }
        if (message.path() == emailEnginePath
            && message.member() == QStringLiteral("CancelDisable")) {
            ++engineCancelCalls;
            const auto cancelRequest =
                message.arguments().value(0).toString();
            const auto cancelGeneration =
                message.arguments().value(1).toULongLong();
            cancelMatched = cancelRequest == requestId
                && cancelGeneration == componentGeneration;
            return answer({QVariantMap{
                {QStringLiteral("version"), quint32(1)},
                {QStringLiteral("requestId"), cancelRequest},
                {QStringLiteral("componentGeneration"),
                 QVariant::fromValue<qulonglong>(cancelGeneration)},
                {QStringLiteral("state"), QStringLiteral("cancelled")},
            }});
        }
        if (message.path() != QStringLiteral("/test")) {
            return false;
        }
        if (message.member() == QStringLiteral("Ready")) {
            return answer({true});
        }
        if (message.member() == QStringLiteral("SetMutation")) {
            mutation = message.arguments().value(0).toInt();
            return answer();
        }
        if (message.member() == QStringLiteral("Stats")) {
            return answer({stats()});
        }
        if (message.member() == QStringLiteral("Quit")) {
            QTimer::singleShot(
                0, QCoreApplication::instance(), &QCoreApplication::quit
            );
            return answer();
        }
        return false;
    }
};

int runConfigFixture(QCoreApplication &application, const QString &root)
{
    auto connection = QDBusConnection::sessionBus();
    ConfigFixture fixture;
    ComponentStore store(
        Tests::componentPathsFor(
            root, QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE)
        ),
        [&fixture](
            const QString &path,
            const Components::ComponentConfiguration &state,
            QString &error
        ) {
            if (fixture.writeFailure) {
                error = QStringLiteral("Synthetic persistence failure");
                return false;
            }
            return Tests::writeBytes(
                path, Components::serializeComponentConfiguration(state)
            );
        }
    );
    ComponentConfigService service(std::move(store), connection);
    if (!connection.registerService(configBus)
        || !connection.registerService(fixtureBus)
        || !connection.registerService(managerBus)
        || !connection.registerVirtualObject(managerPath, &fixture)
        || !connection.registerObject(
            configPath,
            &service,
            QDBusConnection::ExportAllSlots
                | QDBusConnection::ExportAllProperties
        )
        || !connection.registerVirtualObject(
            QStringLiteral("/test"), &fixture
        )) {
        return 2;
    }
    service.applyCatalog(catalog());
    if (!service.available()) {
        return 3;
    }
    return application.exec();
}

int runEndpointFixture(
    QCoreApplication &application,
    const bool activatedEngineOnly
)
{
    if (activatedEngineOnly && QFile::exists(activationFailureSentinel)) {
        return 23;
    }
    auto connection = QDBusConnection::sessionBus();
    EndpointFixture fixture;
    if ((!activatedEngineOnly && !connection.registerService(emailUiBus))
        || !connection.registerService(emailEngineBus)
        || !connection.registerService(endpointControlBus)
        || (!activatedEngineOnly
            && !connection.registerVirtualObject(emailUiPath, &fixture))
        || !connection.registerVirtualObject(emailEnginePath, &fixture)
        || !connection.registerVirtualObject(
            QStringLiteral("/test"), &fixture
        )) {
        return 2;
    }
    return application.exec();
}

} // namespace

class EmaildDisableLifecycleTest final : public QObject {
    Q_OBJECT

private:
    QTemporaryDir root_;
    QProcess configFixture_;
    QProcess endpointFixture_;

    void startEndpoints()
    {
        endpointFixture_.start(
            QCoreApplication::applicationFilePath(),
            {QStringLiteral("--endpoints")}
        );
        QVERIFY(endpointFixture_.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(
            affirmative(endpointControl(QStringLiteral("Ready"))), 5000
        );
    }

    QDBusMessage snapshot() const
    {
        return call(
            configBus,
            configPath,
            configInterface,
            QStringLiteral("GetSnapshot")
        );
    }

    QDBusMessage setEmailEnabled(const bool enabled) const
    {
        const auto before = snapshot();
        if (before.type() != QDBusMessage::ReplyMessage) {
            return before;
        }
        auto state = Components::parseComponentConfiguration(
            before.arguments().value(0).toByteArray(), catalog()
        );
        if (!state) {
            return {};
        }
        state.value->components[emailComponentId].enabled = enabled;
        return call(
            configBus,
            configPath,
            configInterface,
            QStringLiteral("ReplaceSnapshot"),
            {
                before.arguments().value(1),
                catalog().digest,
                Components::serializeComponentConfiguration(*state.value),
            }
        );
    }

    QVariantMap endpointStats() const
    {
        const auto message = endpointControl(QStringLiteral("Stats"));
        if (message.type() != QDBusMessage::ReplyMessage
            || message.arguments().size() != 1) {
            return {};
        }
        return qdbus_cast<QVariantMap>(message.arguments().first());
    }

    bool serviceRegistered(const QString &service) const
    {
        const auto registered = QDBusConnection::sessionBus()
                                    .interface()
                                    ->isServiceRegistered(service);
        return registered.isValid() && registered.value();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(root_.isValid());
        QFile::remove(activationFailureSentinel);
        QVERIFY(QDBusConnection::sessionBus().isConnected());
        for (const auto &service : {
                 configBus,
                 fixtureBus,
                 managerBus,
                 endpointControlBus,
                 emailUiBus,
                 emailEngineBus,
             }) {
            const auto registered = QDBusConnection::sessionBus()
                                        .interface()
                                        ->isServiceRegistered(service);
            QVERIFY(registered.isValid());
            QVERIFY2(!registered.value(),
                     "Emaild lifecycle tests require an empty private bus");
        }
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("XDG_DATA_HOME"), root_.filePath(QStringLiteral("data")));
        configFixture_.setProcessEnvironment(environment);
        configFixture_.start(
            QCoreApplication::applicationFilePath(),
            {QStringLiteral("--config-fixture"), root_.path()}
        );
        QVERIFY(configFixture_.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(
            affirmative(fixtureControl(QStringLiteral("Ready"))), 5000
        );
    }

    void cleanup()
    {
        if (serviceRegistered(endpointControlBus)) {
            endpointControl(QStringLiteral("Quit"));
        }
        if (endpointFixture_.state() != QProcess::NotRunning) {
            if (!endpointFixture_.waitForFinished(5000)) {
                endpointFixture_.kill();
                QVERIFY(endpointFixture_.waitForFinished());
            }
        } else {
            QTRY_VERIFY_WITH_TIMEOUT(
                !serviceRegistered(endpointControlBus), 5000
            );
        }
        QFile::remove(activationFailureSentinel);
        QCOMPARE(
            fixtureControl(QStringLiteral("FailWrites"), {false}).type(),
            QDBusMessage::ReplyMessage
        );
        const auto enabled = setEmailEnabled(true);
        QVERIFY2(
            enabled.type() == QDBusMessage::ReplyMessage,
            qPrintable(enabled.errorName() + QStringLiteral(": ")
                       + enabled.errorMessage())
        );
    }

    void cleanupTestCase()
    {
        if (configFixture_.state() == QProcess::NotRunning) {
            return;
        }
        fixtureControl(QStringLiteral("Quit"));
        QVERIFY(configFixture_.waitForFinished(5000));
        QCOMPARE(configFixture_.exitCode(), 0);
    }

    void scheduledMailWakesOnlyTheEnabledEngine()
    {
        const auto restart = [&] {
            fixtureControl(QStringLiteral("Quit"));
            if (!configFixture_.waitForFinished(5000))
                return false;
            configFixture_.start();
            return configFixture_.waitForStarted();
        };
        const auto path = root_.filePath(QStringLiteral("data/hyprshelld/emaild"));
        QVERIFY(QDir().mkpath(path));
        QFile hint(path + QStringLiteral("/background"));
        QVERIFY(hint.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        hint.close();
        QVERIFY(!serviceRegistered(emailEngineBus));
        QVERIFY(restart());
        QTRY_VERIFY_WITH_TIMEOUT(serviceRegistered(endpointControlBus), 5000);
        QVERIFY(serviceRegistered(emailEngineBus));
        QVERIFY(!serviceRegistered(emailUiBus));
        QCOMPARE(setEmailEnabled(false).type(), QDBusMessage::ReplyMessage);
        endpointControl(QStringLiteral("Quit"));
        QTRY_VERIFY_WITH_TIMEOUT(!serviceRegistered(emailEngineBus), 5000);
        QVERIFY(restart());
        QTRY_VERIFY_WITH_TIMEOUT(affirmative(fixtureControl(QStringLiteral("Ready"))), 5000);
        QTest::qWait(150);
        QVERIFY(!serviceRegistered(emailEngineBus));
        QCOMPARE(setEmailEnabled(true).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY_WITH_TIMEOUT(serviceRegistered(endpointControlBus), 5000);
        QVERIFY(!serviceRegistered(emailUiBus));
        QVERIFY(hint.remove());
    }

    void launcherWithholdsPrivateInputFromUnverifiedWindow()
    {
        startEndpoints();
        const QList<QStringList> requests{
            {QStringLiteral("Private message.EML")},
            {QStringLiteral("--"), QStringLiteral("file:///tmp/Private%20message.eml")},
            {QStringLiteral("mailto:Private+tag@example.test?subject=Hello%20world")},
            {QStringLiteral("--"), QStringLiteral("mailto:?cc=Private@example.test&body=Secret%0D%0Aline")},
        };
        for (const auto &arguments : requests) {
            QProcess launcher;
            launcher.start(QStringLiteral(HYPRSHELLD_EMAIL_TEST_EXECUTABLE), arguments);
            QVERIFY(launcher.waitForFinished(8000));
            QCOMPARE(launcher.exitStatus(), QProcess::NormalExit);
            QCOMPARE(launcher.exitCode(), 1);
            const auto output = launcher.readAllStandardError();
            QVERIFY(output.contains("Could not verify"));
            QVERIFY(!output.contains("Private") && !output.contains("Secret") && !output.contains("Hello"));
            QVERIFY(launcher.readAllStandardOutput().isEmpty());
        }
    }

    void nativeWindowClosesAfterPendingRefresh()
    {
        QProcess app;
        auto env = QProcessEnvironment::systemEnvironment();
        const auto home = root_.path() + QStringLiteral("/native");
        QVERIFY(QDir().mkpath(home));
        QVERIFY(QFile::setPermissions(home, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));
        for (const auto key : {"HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME",
                               "XDG_STATE_HOME", "XDG_RUNTIME_DIR"})
            env.insert(QString::fromLatin1(key), home);
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        env.insert(QStringLiteral("QT_QPA_PLATFORMTHEME"), QStringLiteral("generic"));
        env.insert(QStringLiteral("QT_QUICK_BACKEND"), QStringLiteral("software"));
        env.insert(QStringLiteral("GSETTINGS_BACKEND"), QStringLiteral("memory"));
        app.setProcessEnvironment(env);
        app.start(QStringLiteral(HYPRSHELLD_EMAIL_TEST_EXECUTABLE), {QStringLiteral("--run-service")});
        QVERIFY(app.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(serviceRegistered(emailUiBus), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(endpointStats().value("snapshotCalls").toInt() > 0, 5000);
        // Neither local files nor compose fields may be injected by another bus client.
        const auto denied = [&](const QString &method, const QString &input) {
            const auto reply = call(emailUiBus, emailUiPath + QStringLiteral("/Launcher"),
                QStringLiteral("org.hyprshelld.Email.Launcher"), method, {input});
            QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
            QCOMPARE(reply.arguments(), QVariantList{false});
        };
        denied(QStringLiteral("OpenMessage"), QStringLiteral("/tmp/fixture.eml"));
        denied(QStringLiteral("OpenMailto"), QStringLiteral("mailto:Private@example.test?subject=Secret"));
        QCOMPARE(endpointControl(QStringLiteral("SetMutation"), {11}).type(), QDBusMessage::ReplyMessage);
        const auto before = endpointStats().value("snapshotCalls").toInt();
        QTRY_COMPARE_WITH_TIMEOUT(setEmailEnabled(false).type(), QDBusMessage::ReplyMessage, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(endpointStats().value("snapshotCalls").toInt() > before, 2000);
        // The pending read must trigger reconciliation without waiting for the
        // five-second fallback timer in FirstPartyApplicationLifecycle.
        QTRY_COMPARE_WITH_TIMEOUT(app.state(), QProcess::NotRunning, 3000);
        const auto output = app.readAllStandardError();
        QCOMPARE(app.exitStatus(), QProcess::NormalExit);
        QVERIFY2(app.exitCode() == 0, output.constData());
        QVERIFY(!output.contains("Private@example.test") && !output.contains("Secret"));
        QVERIFY2(!output.contains("failed to load component") && !output.contains("ReferenceError")
            && !output.contains("TypeError") && !output.contains("Unable to assign"), output.constData());
    }

    void completeRetainedWorkAckCommitsCandidateGeneration()
    {
        startEndpoints();
        const auto before = snapshot();
        QCOMPARE(before.type(), QDBusMessage::ReplyMessage);
        const auto expectedGeneration =
            before.arguments().value(1).toULongLong() + 1;

        QCOMPARE(setEmailEnabled(false).type(), QDBusMessage::ReplyMessage);
        const auto stats = endpointStats();
        QCOMPARE(stats.value(QStringLiteral("uiPrepareCalls")).toInt(), 1);
        QCOMPARE(stats.value(QStringLiteral("enginePrepareCalls")).toInt(), 1);
        QCOMPARE(stats.value(QStringLiteral("uiCancelCalls")).toInt(), 0);
        QCOMPARE(stats.value(QStringLiteral("engineCancelCalls")).toInt(), 0);
        QCOMPARE(stats.value(QStringLiteral("componentGeneration")).toULongLong(),
                 expectedGeneration);
        const auto requestId =
            stats.value(QStringLiteral("requestId")).toString();
        QVERIFY(!requestId.isEmpty());
        QVERIFY(!QUuid::fromString(requestId).isNull());

        const auto after = snapshot();
        auto state = Components::parseComponentConfiguration(
            after.arguments().value(0).toByteArray(), catalog()
        );
        QVERIFY(state);
        QVERIFY(!state.value->components.value(emailComponentId).enabled);
        QCOMPARE(state.value->revision, expectedGeneration);
    }

    void invalidRetainedWorkAckFailsClosedAndCancels_data()
    {
        QTest::addColumn<int>("mutation");
        for (int mutation = 1; mutation <= 9; ++mutation) {
            QTest::newRow(qPrintable(QString::number(mutation))) << mutation;
        }
    }

    void invalidRetainedWorkAckFailsClosedAndCancels()
    {
        QFETCH(int, mutation);
        startEndpoints();
        QCOMPARE(
            endpointControl(QStringLiteral("SetMutation"), {mutation}).type(),
            QDBusMessage::ReplyMessage
        );
        const auto before = snapshot();
        const auto result = setEmailEnabled(false);
        QCOMPARE(result.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            result.errorName(),
            QStringLiteral(
                "org.hyprshelld.ComponentConfig1.Error.ApplicationBusy"
            )
        );
        QCOMPARE(snapshot().arguments(), before.arguments());
        const auto stats = endpointStats();
        QCOMPARE(stats.value(QStringLiteral("uiPrepareCalls")).toInt(), 1);
        QCOMPARE(stats.value(QStringLiteral("enginePrepareCalls")).toInt(), 1);
        QCOMPARE(stats.value(QStringLiteral("engineCancelCalls")).toInt(), 1);
        QCOMPARE(stats.value(QStringLiteral("uiCancelCalls")).toInt(), 1);
        QVERIFY(stats.value(QStringLiteral("cancelMatched")).toBool());
    }

    void persistenceFailureCancelsBothPreparedEndpoints()
    {
        startEndpoints();
        QCOMPARE(
            fixtureControl(QStringLiteral("FailWrites"), {true}).type(),
            QDBusMessage::ReplyMessage
        );
        const auto before = snapshot();
        const auto result = setEmailEnabled(false);
        QCOMPARE(result.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            result.errorName(),
            QStringLiteral(
                "org.hyprshelld.ComponentConfig1.Error.PersistenceFailed"
            )
        );
        QCOMPARE(snapshot().arguments(), before.arguments());
        const auto stats = endpointStats();
        QCOMPARE(stats.value(QStringLiteral("engineCancelCalls")).toInt(), 1);
        QCOMPARE(stats.value(QStringLiteral("uiCancelCalls")).toInt(), 1);
        QVERIFY(stats.value(QStringLiteral("cancelMatched")).toBool());
    }

    void absentUiActivatesEngineAndRequiresRetainedWorkAck()
    {
        QVERIFY(!QDBusConnection::sessionBus()
                     .interface()
                     ->isServiceRegistered(emailUiBus)
                     .value());
        QVERIFY(!QDBusConnection::sessionBus()
                     .interface()
                     ->isServiceRegistered(emailEngineBus)
                     .value());
        const auto before = snapshot();
        QCOMPARE(before.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(setEmailEnabled(false).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY_WITH_TIMEOUT(serviceRegistered(endpointControlBus), 5000);
        const auto stats = endpointStats();
        QCOMPARE(stats.value(QStringLiteral("uiPrepareCalls")).toInt(), 0);
        QCOMPARE(stats.value(QStringLiteral("enginePrepareCalls")).toInt(), 1);
        QCOMPARE(stats.value(QStringLiteral("engineCancelCalls")).toInt(), 0);
        QCOMPARE(
            stats.value(QStringLiteral("componentGeneration")).toULongLong(),
            before.arguments().value(1).toULongLong() + 1
        );
    }

    void engineActivationFailureKeepsEmaildEnabled()
    {
        QFile sentinel(activationFailureSentinel);
        QVERIFY(sentinel.open(QIODevice::WriteOnly | QIODevice::Truncate));
        sentinel.close();
        const auto before = snapshot();
        const auto result = setEmailEnabled(false);
        QCOMPARE(result.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            result.errorName(),
            QStringLiteral(
                "org.hyprshelld.ComponentConfig1.Error.ApplicationUnavailable"
            )
        );
        QCOMPARE(snapshot().arguments(), before.arguments());
        QVERIFY(!serviceRegistered(emailEngineBus));
    }

    void engineOwnerDriftFailsClosedAndCancelsPreparedEndpoints()
    {
        startEndpoints();
        QCOMPARE(
            endpointControl(QStringLiteral("SetMutation"), {10}).type(),
            QDBusMessage::ReplyMessage
        );
        const auto before = snapshot();
        const auto result = setEmailEnabled(false);
        QCOMPARE(result.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            result.errorName(),
            QStringLiteral(
                "org.hyprshelld.ComponentConfig1.Error.ApplicationBusy"
            )
        );
        QCOMPARE(snapshot().arguments(), before.arguments());
        const auto stats = endpointStats();
        QCOMPARE(stats.value(QStringLiteral("enginePrepareCalls")).toInt(), 1);
        QCOMPARE(stats.value(QStringLiteral("engineCancelCalls")).toInt(), 1);
        QCOMPARE(stats.value(QStringLiteral("uiCancelCalls")).toInt(), 1);
        QVERIFY(stats.value(QStringLiteral("cancelMatched")).toBool());
    }
};

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (argc == 3
        && QByteArray(argv[1]) == QByteArrayLiteral("--config-fixture")) {
        return runConfigFixture(
            application, QString::fromLocal8Bit(argv[2])
        );
    }
    if (argc == 2
        && QByteArray(argv[1]) == QByteArrayLiteral("--endpoints")) {
        return runEndpointFixture(application, false);
    }
    if (argc == 2
        && QByteArray(argv[1]) == QByteArrayLiteral("--engine-endpoint")) {
        return runEndpointFixture(application, true);
    }
    EmaildDisableLifecycleTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "emaild_disable_lifecycle_test.moc"
