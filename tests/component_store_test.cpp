#include "component_config_test_fixture.h"

#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <limits>

#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld;

namespace {

enum class MonitorRelease { Initial, Cpu, Gpu, Memory, Storage, Health, Sensors, Applications, Sections };

const QString workspaceId = QString::fromLatin1(
    Components::workspaceSwitcherId
);
const QString launcherId = QString::fromLatin1(
    Components::launcherComponentId
);
const QString notificationsId = QString::fromLatin1(Components::notificationsComponentId);
const QString bellInstanceId = QString::fromLatin1(Components::notificationsDefaultInstanceId);
const QString trayId = QString::fromLatin1(Components::systemTrayComponentId);
const QString trayInstanceId = QString::fromLatin1(Components::systemTrayDefaultInstanceId);
const QString audioId = QString::fromLatin1(Components::audioComponentId);
const QString audioInstanceId = QString::fromLatin1(Components::audioDefaultInstanceId);
const QString microphoneId = QString::fromLatin1(Components::microphoneComponentId);
const QString microphoneInstanceId = QString::fromLatin1(Components::microphoneDefaultInstanceId);
const QString mediaId = QString::fromLatin1(Components::mediaComponentId);
const QString mediaInstanceId = QString::fromLatin1(Components::mediaDefaultInstanceId);
const QString bluetoothId = QString::fromLatin1(Components::bluetoothComponentId);
const QString bluetoothInstanceId = QString::fromLatin1(Components::bluetoothDefaultInstanceId);
const QString bluetoothIconDigest = QStringLiteral("4610ccc1c91478697eac4e24199c9171620b475dce9ad4d5719fcef2422399b7");
const QString powerId = QString::fromLatin1(Components::powerComponentId);
const QString powerInstanceId = QString::fromLatin1(Components::powerDefaultInstanceId);
const QString networkId = QString::fromLatin1(Components::networkComponentId);
const QString networkInstanceId = QString::fromLatin1(Components::networkDefaultInstanceId);
const QString timeId = QString::fromLatin1(Components::timeComponentId);
const QString timeInstanceId = QString::fromLatin1(Components::timeDefaultInstanceId);
const QString workspaceInstanceId = QString::fromLatin1(
    Components::workspaceSwitcherDefaultInstanceId
);
const QString launcherInstanceId = QString::fromLatin1(
    Components::launcherDefaultInstanceId
);
const QString mainLayoutId = QString::fromLatin1(
    Components::defaultBarLayoutId
);
const QString previousWorkspaceDigest = QStringLiteral(
    "f4febcab5a093a803d35b93ae5300df3149f9bff5a571c759c771fe61699f0f7"
);

QString defaultsFile()
{
    return QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE);
}

Components::ConfigurationCatalog catalog()
{
    return Tests::configurationCatalog(
        defaultsFile(),
        QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE)
    );
}

Components::ComponentConfiguration protectedDefaultConfiguration()
{
    const auto parsed = Components::parseComponentConfiguration(
        QByteArrayView(Tests::readBytes(defaultsFile())), catalog()
    );
    Q_ASSERT(parsed);
    return *parsed.value;
}

Components::ComponentConfiguration preMediaConfiguration()
{
    auto state = protectedDefaultConfiguration();
    state.components.remove(mediaId);
    state.instances.remove(mediaInstanceId);
    state.bars[mainLayoutId].start.removeAll(mediaInstanceId);
    return state;
}

Components::ComponentConfiguration preBluetoothConfiguration()
{
    auto state = preMediaConfiguration();
    state.components.remove(bluetoothId);
    state.instances.remove(bluetoothInstanceId);
    state.bars[mainLayoutId].end.removeAll(bluetoothInstanceId);
    return state;
}

Components::ComponentConfiguration prePowerConfiguration()
{
    auto state = preBluetoothConfiguration();
    state.components.remove(powerId);
    state.instances.remove(powerInstanceId);
    state.bars[mainLayoutId].end.removeAll(powerInstanceId);
    return state;
}

Components::ComponentConfiguration preNetworkConfiguration()
{
    auto state = prePowerConfiguration();
    state.components.remove(networkId);
    state.instances.remove(networkInstanceId);
    state.bars[mainLayoutId].end.removeAll(networkInstanceId);
    return state;
}

Components::ComponentConfiguration preMicrophoneConfiguration()
{
    auto state = preNetworkConfiguration();
    state.components.remove(microphoneId);
    state.instances.remove(microphoneInstanceId);
    state.bars[mainLayoutId].end.removeAll(microphoneInstanceId);
    return state;
}

Components::ComponentConfiguration preAudioConfiguration()
{
    auto state = preMicrophoneConfiguration();
    state.components.remove(audioId);
    state.instances.remove(audioInstanceId);
    state.bars[mainLayoutId].end.removeAll(audioInstanceId);
    return state;
}

Components::ComponentConfiguration preTrayConfiguration()
{
    auto state = preAudioConfiguration();
    state.components.remove(trayId);
    state.instances.remove(trayInstanceId);
    state.bars[mainLayoutId].end.removeAll(trayInstanceId);
    return state;
}

void addDormantWidget(Components::ComponentConfiguration &state,
                      const QString &componentId, const QString &instanceId)
{
    const auto defaults = protectedDefaultConfiguration();
    state.components.insert(componentId, defaults.components.value(componentId));
    state.components[componentId].enabled = false;
    state.instances.insert(instanceId, defaults.instances.value(instanceId));
    auto &bar = state.bars[mainLayoutId];
    (componentId == mediaId ? bar.start : bar.end).append(instanceId);
}

Components::ComponentConfiguration preLauncherProtectedDefaultConfiguration()
{
    auto state = preTrayConfiguration();
    state.components.remove(QString::fromLatin1(Components::calendardComponentId));
    state.components.remove(QString::fromLatin1(Components::emaildComponentId));
    state.components.remove(QString::fromLatin1(Components::contactsdComponentId));
    state.components.remove(QString::fromLatin1(Components::filesComponentId));
    state.components.remove(QString::fromLatin1(Components::notepaddComponentId));
    state.components.remove(QString::fromLatin1(Components::weatherdComponentId));
    state.components.remove(QString::fromLatin1(Components::clockdComponentId));
    state.components.remove(QString::fromLatin1(Components::calculatordComponentId));
    state.components.remove(notificationsId);
    state.instances.remove(bellInstanceId);
    state.bars[mainLayoutId].end.clear();
    state.components.remove(launcherId);
    state.instances.remove(launcherInstanceId);
    state.bars[mainLayoutId].start.removeAll(launcherInstanceId);
    state.components.remove(timeId);
    state.instances.remove(timeInstanceId);
    state.bars[mainLayoutId].center.removeAll(timeInstanceId);
    return state;
}

Components::ComponentConfiguration launcherMigrationTarget()
{
    auto state = protectedDefaultConfiguration();
    state.revision = 1;
    return state;
}

QJsonObject previousWorkspaceSettings(
    const QString &labelMode,
    const bool showApplications = false,
    const int maximumApplications = 3,
    const bool occupiedOnly = false,
    const QString &scrollMode = QStringLiteral("disabled")
)
{
    return {
        {QStringLiteral("labelMode"), labelMode},
        {QStringLiteral("showApplications"), showApplications},
        {QStringLiteral("maximumApplications"), maximumApplications},
        {QStringLiteral("occupiedOnly"), occupiedOnly},
        {QStringLiteral("scrollMode"), scrollMode},
    };
}

Components::ComponentConfiguration previousWorkspaceConfiguration(
    const QString &labelMode = QStringLiteral("numbers")
)
{
    auto state = protectedDefaultConfiguration();
    state.components.remove(notificationsId);
    state.instances.remove(bellInstanceId);
    state.bars[mainLayoutId].end.removeAll(bellInstanceId);
    state.components.remove(launcherId);
    state.instances.remove(launcherInstanceId);
    state.bars[mainLayoutId].start.removeAll(launcherInstanceId);
    state.components[workspaceId].packageDigest = previousWorkspaceDigest;
    state.instances[workspaceInstanceId].settings = previousWorkspaceSettings(
        labelMode
    );
    return state;
}

bool createFifo(const QString &path)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }
    const auto encoded = QFile::encodeName(path);
    return ::mkfifo(encoded.constData(), 0600) == 0;
}

bool createSymlink(const QString &target, const QString &path)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }
    const auto encodedTarget = QFile::encodeName(target);
    const auto encodedPath = QFile::encodeName(path);
    return ::symlink(encodedTarget.constData(), encodedPath.constData()) == 0;
}

} // namespace

class ComponentStoreTest final : public QObject {
    Q_OBJECT

private slots:
    void existingClocksKeepTheirClickActionAndPlacement_data()
    {
        QTest::addColumn<QString>("digest");
        QTest::addColumn<QJsonObject>("savedFace");
        QTest::newRow("original-empty") << QStringLiteral(
            "b65ea18ba90e590f632c1592e3a6d0666c63cd5eba6d1db5c61fe102e69fb2ad") << QJsonObject{};
        QTest::newRow("date-and-time-custom") << QStringLiteral(
            "3e1b5796578250455d37940577fef60e7761030d6a4114fff365aa225d4beea8")
            << QJsonObject{{QStringLiteral("displayMode"), QStringLiteral("date")},
                           {QStringLiteral("dateStyle"), QStringLiteral("custom")},
                           {QStringLiteral("customDateFormat"), QStringLiteral("ddd d MMM")}};
        const auto monthDigest = QStringLiteral(
            "08ad7603de4cdbe47582db71c3fd7546e16c2c6366e2f8f53d8bd311c1e3df21");
        QJsonObject monthFace{{QStringLiteral("displayMode"), QStringLiteral("time")},
                              {QStringLiteral("dateStyle"), QStringLiteral("custom")},
                              {QStringLiteral("customDateFormat"), QStringLiteral("dddd d MMMM")},
                              {QStringLiteral("clickAction"), QStringLiteral("calendar")}};
        QTest::newRow("month-calendar-click") << monthDigest << monthFace;
        monthFace.insert(QStringLiteral("clickAction"), QStringLiteral("time-settings"));
        QTest::newRow("month-time-settings-click") << monthDigest << monthFace;
        monthFace.insert(QStringLiteral("layout"), QStringLiteral("stacked"));
        monthFace.insert(QStringLiteral("order"), QStringLiteral("date-first"));
        monthFace.insert(QStringLiteral("emphasis"), QStringLiteral("date"));
        QTest::newRow("stacked-custom-clock") << QStringLiteral(
            "f1ebd7e9014d338b6fdb6f9727f41a5106ec152cf369c1b6165d7fde0bd7b12d") << monthFace;
        monthFace.insert(QStringLiteral("showLocalEvents"), false);
        QTest::newRow("hidden-local-agenda") << QStringLiteral(
            "eb9a9b5b2ebdc48af7f3d418f95624257b30f5544677db2ae18aa8b43000a839") << monthFace;
        monthFace.insert(QStringLiteral("sharedCalendars"), QJsonArray{
            QStringLiteral("a0121dba-6e73-48aa-8eec-9289e92afa2d")});
        QTest::newRow("selected-shared-calendar") << QStringLiteral(
            "e11b83d6c2d7c3f6f88f12325269fc871c301917ee5903044cf1c6a362fa83cf") << monthFace;
    }

    void existingClocksKeepTheirClickActionAndPlacement()
    {
        QFETCH(QString, digest);
        QFETCH(QJsonObject, savedFace);
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        auto previous = protectedDefaultConfiguration();
        previous.components[timeId].packageDigest = digest;
        previous.instances[timeInstanceId].settings = savedFace;
        const auto extraId = QStringLiteral("6c20d7c6-3791-4bf1-87bf-46e66a554245");
        previous.instances.insert(extraId, previous.instances[timeInstanceId]);
        previous.instances[extraId].enabled = false;
        if (!savedFace.isEmpty())
            previous.instances[extraId].settings.insert(QStringLiteral("displayMode"), QStringLiteral("date-time"));
        auto bar = previous.bars.take(mainLayoutId);
        bar.outputs = {.mode = QStringLiteral("named"), .names = {QStringLiteral("DP-4")}};
        bar.center.clear();
        bar.end.append(timeInstanceId);
        bar.start.append(extraId);
        previous.bars.insert(QStringLiteral("secondary"), bar);
        previous.revision = 8;
        QVERIFY(Tests::writeBytes(paths.activeFile, Components::serializeComponentConfiguration(previous)));

        auto expected = previous;
        ++expected.revision;
        expected.components[timeId].packageDigest = catalog().entries.value(timeId).packageDigest;
        for (const auto &id : {timeInstanceId, extraId}) {
            if (savedFace.isEmpty())
                expected.instances[id].settings = Components::legacyTimeSettings();
            else {
                auto &settings = expected.instances[id].settings;
                if (!settings.contains(QStringLiteral("clickAction")))
                    settings.insert(QStringLiteral("clickAction"), QStringLiteral("time-settings"));
                if (!settings.contains(QStringLiteral("layout"))) {
                    settings.insert(QStringLiteral("layout"), QStringLiteral("inline"));
                    settings.insert(QStringLiteral("order"), QStringLiteral("time-first"));
                    settings.insert(QStringLiteral("emphasis"), QStringLiteral("equal"));
                }
                if (!settings.contains(QStringLiteral("showLocalEvents")))
                    settings.insert(QStringLiteral("showLocalEvents"), true);
                if (!settings.contains(QStringLiteral("sharedCalendars")))
                    settings.insert(QStringLiteral("sharedCalendars"), QJsonArray{});
                settings.insert(QStringLiteral("stackAlignment"), QStringLiteral("center"));
            }
        }
        ComponentStore store(paths);
        const auto loaded = store.load(catalog());
        QVERIFY2(loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QCOMPARE(store.load(catalog()).state, expected);
        QCOMPARE(Tests::readBytes(paths.activeFile), Components::serializeComponentConfiguration(expected));
        QCOMPARE(Tests::readBytes(paths.recoveryFile), Tests::readBytes(paths.activeFile));
    }

    void sparseClocksKeepTheirHistoricalSchemaDefaults_data()
    {
        QTest::addColumn<QString>("digest");
        QTest::addColumn<QString>("defaultAction");
        QTest::newRow("date-and-time") << QStringLiteral(
            "3e1b5796578250455d37940577fef60e7761030d6a4114fff365aa225d4beea8") << QStringLiteral("time-settings");
        QTest::newRow("month-popout") << QStringLiteral(
            "08ad7603de4cdbe47582db71c3fd7546e16c2c6366e2f8f53d8bd311c1e3df21") << QStringLiteral("calendar");
        QTest::newRow("local-agenda") << QStringLiteral(
            "eb9a9b5b2ebdc48af7f3d418f95624257b30f5544677db2ae18aa8b43000a839") << QStringLiteral("calendar");
    }

    void sparseClocksKeepTheirHistoricalSchemaDefaults()
    {
        QFETCH(QString, digest);
        QFETCH(QString, defaultAction);
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        auto previous = protectedDefaultConfiguration();
        previous.components[timeId].packageDigest = digest;
        previous.instances[timeInstanceId].settings = {};
        const auto extraId = QStringLiteral("ffffffff-3791-4bf1-87bf-46e66a554245");
        previous.instances.insert(extraId, previous.instances[timeInstanceId]);
        previous.instances[extraId].settings = {{QStringLiteral("dateStyle"), QStringLiteral("long")}};
        previous.bars[mainLayoutId].end.append(extraId);
        QVERIFY(Tests::writeBytes(paths.activeFile, Components::serializeComponentConfiguration(previous)));

        ComponentStore store(paths);
        const auto loaded = store.load(catalog());
        QVERIFY2(loaded.writable, qPrintable(loaded.error));
        auto expected = Components::timeDefaultSettings();
        expected.insert(QStringLiteral("clickAction"), defaultAction);
        QCOMPARE(expected.value(QStringLiteral("displayMode")).toString(), QStringLiteral("date-time"));
        QCOMPARE(loaded.state.instances.value(timeInstanceId).settings, expected);
        expected.insert(QStringLiteral("dateStyle"), QStringLiteral("long"));
        QCOMPARE(loaded.state.instances.value(extraId).settings, expected);
    }

    void unrecognizedMonthSettingsPreserveAllInstances()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        auto previous = protectedDefaultConfiguration();
        previous.components[timeId].packageDigest = QStringLiteral(
            "08ad7603de4cdbe47582db71c3fd7546e16c2c6366e2f8f53d8bd311c1e3df21");
        previous.instances[timeInstanceId].settings = {{QStringLiteral("clickAction"), QStringLiteral("calendar")}};
        const auto extraId = QStringLiteral("ffffffff-3791-4bf1-87bf-46e66a554245");
        previous.instances.insert(extraId, previous.instances[timeInstanceId]);
        previous.instances[extraId].settings.insert(QStringLiteral("clickAction"), QStringLiteral("unknown"));
        previous.bars[mainLayoutId].end.append(extraId);
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));

        ComponentStore store(paths);
        const auto loaded = store.load(catalog());
        QVERIFY2(loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, previous);
        QCOMPARE(Tests::readBytes(paths.activeFile), bytes);
    }

    void sharedSecondsReadPrecedesNarrowComponentRetirement()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        auto previous = protectedDefaultConfiguration();
        previous.components[timeId].packageDigest = QStringLiteral(
            "2dc29c826dab275d9db8da1f21575a3d5cbef38b0f20d2ba060693f55ef3f86c");
        previous.components[timeId].enabled = false;
        previous.instances[timeInstanceId].enabled = false;
        previous.instances[timeInstanceId].settings = {{QStringLiteral("showSeconds"), true}};
        previous.revision = 41;
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        ComponentStore store(paths);
        QString error;
        QCOMPARE(store.legacyTimeShowSeconds(error), std::optional(true));
        QVERIFY(error.isEmpty());
        QCOMPARE(Tests::readBytes(paths.activeFile), bytes);
        const auto migrated = store.load(catalog());
        QVERIFY2(migrated.available, qPrintable(migrated.error));
        auto expected = previous;
        expected.components[timeId].packageDigest = catalog().entries.value(timeId).packageDigest;
        expected.instances[timeInstanceId].settings = Components::legacyTimeSettings();
        expected.revision = 42;
        QCOMPARE(migrated.state, expected);
        QCOMPARE(store.load(catalog()).state, expected);
        QVERIFY(!store.legacyTimeShowSeconds(error).has_value());
        QVERIFY(error.isEmpty());
        QVERIFY(Tests::writeBytes(paths.activeFile, QByteArrayLiteral("broken")));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        QCOMPARE(store.legacyTimeShowSeconds(error), std::optional(true));
        QVERIFY(error.isEmpty());
        QVERIFY(Tests::writeBytes(paths.recoveryFile, QByteArrayLiteral("broken")));
        QVERIFY(!store.legacyTimeShowSeconds(error).has_value());
        QVERIFY(!error.isEmpty());
        previous.instances[timeInstanceId].settings = {};
        const auto defaultBytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, defaultBytes));
        QCOMPARE(store.legacyTimeShowSeconds(error), std::optional(false));
        QVERIFY(error.isEmpty());
        QVERIFY2(store.load(catalog()).available, qPrintable(error));
    }
    void createsExactFirstRunDefaults()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        QVERIFY(loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Normal);
        QCOMPARE(
            Tests::readBytes(paths.activeFile),
            Tests::readBytes(paths.recoveryFile)
        );
        const auto verifyPrivate = [](const QString &path) {
            const auto permissions = QFileInfo(path).permissions();
            QVERIFY(permissions.testFlag(QFileDevice::ReadOwner));
            QVERIFY(permissions.testFlag(QFileDevice::WriteOwner));
            QVERIFY(!(permissions & (
                QFileDevice::ReadGroup | QFileDevice::WriteGroup
                    | QFileDevice::ExeGroup | QFileDevice::ReadOther
                    | QFileDevice::WriteOther | QFileDevice::ExeOther
            )));
        };
        verifyPrivate(paths.activeFile);
        verifyPrivate(paths.recoveryFile);
        QCOMPARE(loaded.state.revision, quint64(0));
        QCOMPARE(loaded.state.components.size(), 19);
        QCOMPARE(loaded.state.instances.size(), 11);
        QCOMPARE(loaded.state.bars.first().center, QStringList{timeInstanceId});
        QCOMPARE(loaded.state.bars.first().end, QStringList({trayInstanceId, networkInstanceId, bluetoothInstanceId, audioInstanceId, microphoneInstanceId, bellInstanceId, powerInstanceId}));
        QCOMPARE(loaded.state.bars.first().outputs.mode, QStringLiteral("all"));
        QCOMPARE(
            loaded.state.bars.first().start,
            QStringList({
                QString::fromLatin1(Components::launcherDefaultInstanceId),
                QString::fromLatin1(
                    Components::workspaceSwitcherDefaultInstanceId
                ),
                mediaInstanceId,
            })
        );
    }

    void migratesUntouchedPreLauncherProtectedDefault()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        const auto previous = preLauncherProtectedDefaultConfiguration();
        const auto previousBytes =
            Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, previousBytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, previousBytes));

        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        QVERIFY(loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Normal);
        QCOMPARE(loaded.state, launcherMigrationTarget());
        QCOMPARE(loaded.state.revision, quint64(1));
        QCOMPARE(
            Tests::readBytes(paths.activeFile),
            Components::serializeComponentConfiguration(loaded.state)
        );
        QCOMPARE(
            Tests::readBytes(paths.recoveryFile),
            Components::serializeComponentConfiguration(loaded.state)
        );

        const auto restarted = ComponentStore(paths).load(catalog());
        QVERIFY2(restarted.available, qPrintable(restarted.error));
        QVERIFY(restarted.writable);
        QCOMPARE(restarted.state, loaded.state);
        QCOMPARE(restarted.state.revision, quint64(1));
    }

    void recognizesOnlyExactPreLauncherProtectedDefaultMigration()
    {
        const ComponentStore store({
            .activeFile = QStringLiteral("active"),
            .recoveryFile = QStringLiteral("recovery"),
            .defaultsFile = QStringLiteral("defaults"),
        });
        const auto previous = preLauncherProtectedDefaultConfiguration();
        const auto expected = launcherMigrationTarget();
        const auto currentCatalog = catalog();

        QVERIFY(store.recognizesMigration(previous, expected, currentCatalog));

        auto wrongTarget = expected;
        wrongTarget.bars[mainLayoutId].start.move(0, 1);
        QVERIFY(!store.recognizesMigration(
            previous, wrongTarget, currentCatalog
        ));

        QVector<Components::ComponentConfiguration> customSources;
        auto revised = previous;
        revised.revision = 1;
        customSources.append(revised);
        auto disabled = previous;
        disabled.components[workspaceId].enabled = false;
        customSources.append(disabled);
        auto configured = previous;
        configured.instances[workspaceInstanceId].settings.insert(
            QStringLiteral("occupiedOnly"), true
        );
        customSources.append(configured);
        auto repositioned = previous;
        repositioned.bars[mainLayoutId].start.clear();
        repositioned.bars[mainLayoutId].center = {workspaceInstanceId};
        customSources.append(repositioned);

        for (const auto &custom : customSources) {
            QVERIFY(!store.recognizesMigration(
                custom, expected, currentCatalog
            ));
        }
    }

    void existingCustomLayoutIsNotExpandedWithLauncher()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );

        auto customized = preLauncherProtectedDefaultConfiguration();
        customized.bars[mainLayoutId].start.clear();
        customized.bars[mainLayoutId].center = {workspaceInstanceId};

        const auto customizedBytes =
            Components::serializeComponentConfiguration(customized);
        QVERIFY(Tests::writeBytes(paths.activeFile, customizedBytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, customizedBytes));

        const auto reloaded = ComponentStore(paths).load(catalog());
        QVERIFY2(reloaded.available, qPrintable(reloaded.error));
        QVERIFY(reloaded.writable);
        QCOMPARE(reloaded.loadState, ComponentLoadState::Normal);
        auto expected = customized;
        const auto defaults = protectedDefaultConfiguration();
        const auto calendardId = QString::fromLatin1(Components::calendardComponentId);
        const auto emaildId = QString::fromLatin1(Components::emaildComponentId);
        const auto contactsdId = QString::fromLatin1(Components::contactsdComponentId);
        const auto filesId = QString::fromLatin1(Components::filesComponentId);
        const auto notepaddId = QString::fromLatin1(Components::notepaddComponentId);
        const auto weatherdId = QString::fromLatin1(Components::weatherdComponentId);
        const auto clockdId = QString::fromLatin1(Components::clockdComponentId);
        const auto calculatordId = QString::fromLatin1(Components::calculatordComponentId);
        expected.components.insert(calendardId, defaults.components.value(calendardId));
        expected.components.insert(emaildId, defaults.components.value(emaildId));
        expected.components.insert(contactsdId, defaults.components.value(contactsdId));
        expected.components.insert(filesId, defaults.components.value(filesId));
        expected.components.insert(notepaddId, defaults.components.value(notepaddId));
        expected.components.insert(weatherdId, defaults.components.value(weatherdId));
        expected.components.insert(clockdId, defaults.components.value(clockdId));
        expected.components.insert(calculatordId, defaults.components.value(calculatordId));
        expected.components.insert(timeId, defaults.components.value(timeId));
        expected.instances.insert(timeInstanceId, defaults.instances.value(timeInstanceId));
        expected.bars[mainLayoutId].center.append(timeInstanceId);
        addDormantWidget(expected, trayId, trayInstanceId);
        addDormantWidget(expected, audioId, audioInstanceId);
        addDormantWidget(expected, microphoneId, microphoneInstanceId);
        addDormantWidget(expected, networkId, networkInstanceId);
        addDormantWidget(expected, powerId, powerInstanceId);
        addDormantWidget(expected, bluetoothId, bluetoothInstanceId);
        addDormantWidget(expected, mediaId, mediaInstanceId);
        expected.revision = 1;
        QCOMPARE(reloaded.state, expected);
        QCOMPARE(Tests::readBytes(paths.activeFile),
            Components::serializeComponentConfiguration(expected));
        QCOMPARE(Tests::readBytes(paths.recoveryFile),
            Components::serializeComponentConfiguration(expected));
        QVERIFY(!reloaded.state.components.contains(launcherId));
        QVERIFY(!reloaded.state.instances.contains(launcherInstanceId));
        QCOMPARE(reloaded.state.revision, quint64(1));
        QCOMPARE(
            reloaded.state.bars.value(mainLayoutId).center,
            QStringList({workspaceInstanceId, timeInstanceId})
        );
    }

    void calculatorMigrationPreservesUserChoices()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const auto id = QString::fromLatin1(Components::calculatordComponentId);
        auto previous = protectedDefaultConfiguration();
        const auto calculator = previous.components.take(id);
        previous.components[QString::fromLatin1(Components::clockdComponentId)].enabled = false;
        previous.bars[mainLayoutId].start.move(0, 1);
        previous.revision = 42;
        const auto save = [&](const Components::ComponentConfiguration &state) {
            const auto bytes = Components::serializeComponentConfiguration(state);
            return Tests::writeBytes(paths.activeFile, bytes) && Tests::writeBytes(paths.recoveryFile, bytes);
        };
        QVERIFY(save(previous));
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        auto expected = previous;
        expected.components.insert(id, calculator);
        ++expected.revision;
        QCOMPARE(loaded.state, expected);
        QVERIFY(loaded.state.components.value(id).enabled);

        expected.components[id].enabled = false;
        ++expected.revision;
        QVERIFY(save(expected));
        const auto disabled = ComponentStore(paths).load(catalog());
        QVERIFY2(disabled.available, qPrintable(disabled.error));
        QCOMPARE(disabled.state, expected);
    }

    void introducesBellOnlyOnPreviousStockLayout_data()
    {
        QTest::addColumn<QString>("layout");
        for (const auto *name : {"previous-stock", "reordered", "different-bar", "removed", "disabled"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }

    void introducesBellOnlyOnPreviousStockLayout()
    {
        QFETCH(QString, layout);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        auto previous = preTrayConfiguration();
        previous.revision = 12;
        if (layout == QStringLiteral("disabled")) {
            previous.instances[bellInstanceId].enabled = false;
        } else {
            previous.bars[mainLayoutId].end.clear();
            previous.instances.remove(bellInstanceId);
            if (layout != QStringLiteral("removed"))
                previous.components.remove(notificationsId);
        }
        if (layout == QStringLiteral("reordered"))
            previous.bars[mainLayoutId].start.swapItemsAt(0, 1);
        if (layout == QStringLiteral("different-bar"))
            previous.bars.insert(QStringLiteral("custom"), previous.bars.take(mainLayoutId));

        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available && loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.loadState, ComponentLoadState::Normal);
        auto expected = previous;
        if (layout == QStringLiteral("previous-stock")) {
            expected = protectedDefaultConfiguration();
            expected.revision = previous.revision + 1;
        } else if (expected.bars.contains(mainLayoutId)) {
            addDormantWidget(expected, trayId, trayInstanceId);
            addDormantWidget(expected, audioId, audioInstanceId);
            addDormantWidget(expected, microphoneId, microphoneInstanceId);
            addDormantWidget(expected, networkId, networkInstanceId);
            addDormantWidget(expected, powerId, powerInstanceId);
            addDormantWidget(expected, bluetoothId, bluetoothInstanceId);
            addDormantWidget(expected, mediaId, mediaInstanceId);
            ++expected.revision;
        }
        QCOMPARE(loaded.state, expected);
        QCOMPARE(ComponentStore(paths).load(catalog()).state, expected);
        const auto expectedBytes = Components::serializeComponentConfiguration(expected);
        QCOMPARE(Tests::readBytes(paths.activeFile), expectedBytes);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), expectedBytes);
    }

    void audioDisplayUpgradeRetainsEveryPlacementAndDisabledState()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const auto live = catalog();
        auto legacy = protectedDefaultConfiguration();
        legacy.revision = 9;
        const auto copy = QStringLiteral("7b033a94-94e3-4e82-b92c-266e8a02220f");
        legacy.instances[copy] = {.componentId = audioId, .enabled = false};
        auto layout = legacy.bars.take(mainLayoutId);
        layout.start.append(copy);
        layout.end.move(2, 0);
        legacy.bars.insert(QStringLiteral("custom"), layout);
        legacy.components[microphoneId].enabled = false;
        legacy.instances[audioInstanceId].enabled = false;
        legacy.components[audioId].packageDigest = QStringLiteral("71b2f358fa2a26e0cbf95c7605236a6095204c85a6af2f32858b6f80bc16921e");
        legacy.components[microphoneId].packageDigest = QStringLiteral("d026d70e10d3f49e6d2b8eba9a75d04fe916b809743e4eaad67bac5dc0c98c32");
        legacy.instances[audioInstanceId].settings = {};
        legacy.instances[microphoneInstanceId].settings = {};

        const auto bytes = Components::serializeComponentConfiguration(legacy);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        auto expected = legacy;
        ++expected.revision;
        for (const auto &id : {audioId, microphoneId})
            expected.components[id].packageDigest = live.entries.value(id).packageDigest;
        for (const auto &id : {audioInstanceId, microphoneInstanceId, copy})
            expected.instances[id].settings = Components::audioWidgetDefaults();
        const ComponentStore store(paths);
        const auto loaded = store.load(live);
        QVERIFY2(loaded.available && loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QCOMPARE(store.load(live).state, expected);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), Components::serializeComponentConfiguration(expected));

        legacy.instances[copy].settings = {{QStringLiteral("unexpected"), true}};
        QVERIFY(Tests::writeBytes(paths.activeFile, Components::serializeComponentConfiguration(legacy)));
        const auto retained = store.load(live);
        QCOMPARE(retained.state.components.value(audioId), legacy.components.value(audioId));
        QCOMPARE(retained.state.instances.value(copy), legacy.instances.value(copy));
        QCOMPARE(retained.state.components.value(microphoneId), expected.components.value(microphoneId));
    }

    void numericAudioFacesAcquireCenteredAlignmentIndependently()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const auto live = catalog();
        auto legacy = protectedDefaultConfiguration();
        const auto copy = QStringLiteral("84ada42b-9df0-4d5e-9773-0c174fa493c6");
        legacy.instances[copy] = {.componentId = audioId, .enabled = false};
        legacy.bars[mainLayoutId].start.prepend(copy);
        legacy.components[microphoneId].enabled = false;
        legacy.components[audioId].packageDigest = QStringLiteral("9125de8f5e7fb1a91fbf867699069bf856168f3f6879cca92aa1c0e8b07e8369");
        legacy.components[microphoneId].packageDigest = QStringLiteral("b647c3de31bd1e25593ce74a051db68a12ab6bc19e4cadfdd7c90a8e7728e17d");
        legacy.instances[audioInstanceId].settings.remove(QStringLiteral("stackAlignment"));
        legacy.instances[audioInstanceId].settings[QStringLiteral("showLevel")] = true;
        legacy.instances[audioInstanceId].settings[QStringLiteral("layout")] = QStringLiteral("stacked");
        legacy.instances[audioInstanceId].settings[QStringLiteral("unit")] = QStringLiteral("decibels");
        legacy.instances[microphoneInstanceId].settings = {{QStringLiteral("order"), QStringLiteral("value-first")}};
        legacy.revision = 4;
        QVERIFY(Tests::writeBytes(paths.activeFile, Components::serializeComponentConfiguration(legacy)));

        auto expected = legacy;
        ++expected.revision;
        for (const auto &component : {audioId, microphoneId})
            expected.components[component].packageDigest = live.entries.value(component).packageDigest;
        expected.instances[audioInstanceId].settings[QStringLiteral("stackAlignment")] = QStringLiteral("center");
        expected.instances[copy].settings = Components::audioWidgetDefaults();
        expected.instances[microphoneInstanceId].settings = Components::audioWidgetDefaults();
        expected.instances[microphoneInstanceId].settings[QStringLiteral("order")] = QStringLiteral("value-first");
        ComponentStore store(paths);
        const auto upgraded = store.load(live);
        QVERIFY2(upgraded.writable, qPrintable(upgraded.error));
        QCOMPARE(upgraded.state, expected);
        QCOMPARE(store.load(live).state, expected);
    }

    void iconWidgetUpgradePreservesUserLayout_data()
    {
        QTest::addColumn<QString>("componentId");
        QTest::addColumn<QString>("layout");
        QTest::addColumn<QString>("oldDigest");
        const QString initial = QStringLiteral("721efd23e15d27a306d91d6ebb8f3444ae24a15ce9ed7e7c39b55d4531cc74cb");
        const QString chooser = QStringLiteral("071c4bc6a0444aa3f205ff1cfc77551459fc3fd53e4ce3cfb0cd14487b02d067");
        const QString management = QStringLiteral("d0eea73e6bb6f329a55d2724810703d1d4bdc18ee90f1dfb4f768c49ec65ab3e");
        for (const auto &digest : {initial, chooser, management, bluetoothIconDigest}) {
            const auto &id = digest == bluetoothIconDigest ? bluetoothId : networkId;
            for (auto layout : {"stock", "custom", "removed"})
                QTest::addRow("%s-%s", qPrintable(digest.left(8)), layout) << id << QString::fromLatin1(layout) << digest;
        }
    }

    void iconWidgetUpgradePreservesUserLayout()
    {
        QFETCH(QString, componentId);
        QFETCH(QString, layout);
        QFETCH(QString, oldDigest);
        const auto &instanceId = componentId == bluetoothId ? bluetoothInstanceId : networkInstanceId;
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const auto live = catalog();
        ComponentStore store(paths);
        auto previous = protectedDefaultConfiguration();
        previous.revision = 12;
        previous.components[componentId].packageDigest = oldDigest;
        previous.instances[instanceId].settings = {};
        if (layout == u"custom") {
            previous.components[componentId].enabled = false;
            previous.instances[instanceId].enabled = false;
            const auto copy = QStringLiteral("38dc3fa1-50e7-4a76-986a-e0372abfaa03");
            previous.instances[copy] = {.componentId = componentId, .enabled = true};
            auto bar = previous.bars.take(mainLayoutId);
            bar.end.removeAll(instanceId);
            bar.start.prepend(instanceId);
            bar.center.append(copy);
            previous.bars.insert(QStringLiteral("custom"), bar);
        } else if (layout == u"removed") {
            previous.bars[mainLayoutId].end.removeAll(instanceId);
            previous.instances.remove(instanceId);
        }
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        auto expected = previous;
        expected.components[componentId].packageDigest = live.entries.value(componentId).packageDigest;
        for (auto &instance : expected.instances)
            if (instance.componentId == componentId)
                instance.settings = Components::statusWidgetDefaults(componentId);
        expected.revision++;
        const auto loaded = store.load(live);
        QVERIFY2(loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QVERIFY(store.recognizesMigration(previous, expected, live));
        QCOMPARE(store.load(live).state, expected);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), Components::serializeComponentConfiguration(expected));
    }

    void privacyUpgradeRetainsPlacementAndAppearance_data()
    {
        QTest::addColumn<QString>("oldDigest");
        QTest::newRow("screen") << QStringLiteral("ed8e2bc7ff8e31a8052dd3f6256195162b681b5b54fd939f4d33aadac2c72194");
        QTest::newRow("devices") << QStringLiteral("a80efc095bd17a9db962c2e9467d953543d299c5d9bda886af21660a4187151c");
    }

    void privacyUpgradeRetainsPlacementAndAppearance()
    {
        QFETCH(QString, oldDigest);
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const auto live = catalog();
        ComponentStore store(paths);
        const auto id = QString::fromLatin1(Components::privacyIndicatorComponentId);
        const auto first = QStringLiteral("74d87475-d3c3-46e8-9124-e6eb79e7816a");
        const auto second = QStringLiteral("387c8554-c657-4b45-93ed-735b4305dbfe");
        auto previous = protectedDefaultConfiguration();
        previous.revision = 8;
        previous.components.insert(id, {.packageDigest = oldDigest, .enabled = true});
        previous.instances.insert(first, {.componentId = id, .enabled = true, .settings = {
            {QStringLiteral("showIdle"), false},
            {QStringLiteral("idleColor"), QStringLiteral("secondary")},
            {QStringLiteral("captureColor"), QStringLiteral("#4597bd")},
        }});
        previous.instances.insert(second, {.componentId = id, .enabled = false});
        previous.bars[mainLayoutId].start.prepend(first);
        previous.bars[mainLayoutId].end.append(second);

        auto malformed = previous;
        malformed.instances[second].settings.insert(QStringLiteral("idleColor"), QStringLiteral("other"));
        QVERIFY(!store.migrate(malformed, live).changed);
        malformed = previous;
        malformed.instances[second].settings.insert(QStringLiteral("checkUsbCameras"), true);
        QVERIFY(!store.migrate(malformed, live).changed);

        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        auto expected = previous;
        ++expected.revision;
        expected.components[id].packageDigest = live.entries.value(id).packageDigest;
        expected.instances[first].settings.insert(QStringLiteral("checkUsbCameras"), false);
        expected.instances[second].settings = Components::privacyIndicatorWidgetDefaults();
        const auto loaded = store.load(live);
        QVERIFY2(loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QVERIFY(store.recognizesMigration(previous, expected, live));
        QCOMPARE(store.load(live).state, expected);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), Components::serializeComponentConfiguration(expected));
    }

    void keyboardLayoutUpgradePreservesEveryInstance()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const auto live = catalog();
        ComponentStore store(paths);
        const auto id = QString::fromLatin1(Components::keyboardLayoutComponentId);
        const auto first = QStringLiteral("5bf1b129-5319-46d7-a84f-19d838db4ef6");
        const auto second = QStringLiteral("b5e1782d-580c-424f-9094-1282456f73c7");
        auto previous = protectedDefaultConfiguration();
        previous.revision = 12;
        previous.components.insert(id, {
            .packageDigest = QStringLiteral("6be393b1f6283a8d1f2745c5254784974fb1dafa2220270bb4d2ea365cc2c6de"),
            .enabled = true,
        });
        previous.instances.insert(first, {.componentId = id, .enabled = true, .settings = {
            {QStringLiteral("display"), QStringLiteral("name")},
            {QStringLiteral("showCapsLock"), true},
            {QStringLiteral("showNumLock"), false},
        }});
        previous.instances.insert(second, {.componentId = id, .enabled = false});
        previous.bars[mainLayoutId].start.prepend(first);
        previous.bars[mainLayoutId].end.append(second);

        auto malformed = previous;
        malformed.instances[second].settings.insert(QStringLiteral("keyboard"), QStringLiteral("usb"));
        QVERIFY(!store.migrate(malformed, live).changed);

        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        auto expected = previous;
        ++expected.revision;
        expected.components[id].packageDigest = live.entries.value(id).packageDigest;
        expected.instances[first].settings.insert(QStringLiteral("keyboard"), QStringLiteral(""));
        expected.instances[second].settings = Components::keyboardLayoutWidgetDefaults();
        const auto loaded = store.load(live);
        QVERIFY2(loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QVERIFY(store.recognizesMigration(previous, expected, live));
        QCOMPARE(store.load(live).state, expected);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), Components::serializeComponentConfiguration(expected));
    }

    void systemMonitorUpgradePreservesPreferences_data()
    {
        QTest::addColumn<QString>("digest");
        QTest::addColumn<MonitorRelease>("release");
        QTest::newRow("initial")
            << QStringLiteral("df28d39b27c3e7ec6e6d686d06b16af842d1f9206fd30f3ee667c611c424fa49")
            << MonitorRelease::Initial;
        QTest::newRow("cpu-controls")
            << QStringLiteral("1472e205f6e896ca488fcc210cec034509ce02e96fb3735dbfb764cce9e0620e")
            << MonitorRelease::Cpu;
        QTest::newRow("gpu-controls")
            << QStringLiteral("17f5e46f42a224be19830d62bddf5fbedcd0634456645550ba16927b68938a98")
            << MonitorRelease::Gpu;
        QTest::newRow("memory-controls")
            << QStringLiteral("750c33891e7cbfc892afee92aa3f770b284726eda553e04800f6c1348ca14905")
            << MonitorRelease::Memory;
        QTest::newRow("storage-controls")
            << QStringLiteral("a6cfa2b4cc1030ebc3163c086d92e20e3f4abe43f81be0669628894d49710ebc")
            << MonitorRelease::Storage;
        QTest::newRow("health-controls")
            << QStringLiteral("f806302f28d000dd8fb69315d804912673cc92a302b6bd215329c964ed961919")
            << MonitorRelease::Health;
        QTest::newRow("sensor-controls")
            << QStringLiteral("80e099f7c49a2d36a55a87804d675f6ae0508fc9ba69a9b53a6830d0b8bdc7c9")
            << MonitorRelease::Sensors;
        QTest::newRow("application-controls")
            << QStringLiteral("cc0185b8a3fe1bd402706251d2ce125b90817e96c7ac65fa8e2d112ada66cd9f")
            << MonitorRelease::Applications;
        QTest::newRow("section-controls")
            << QStringLiteral("c8d3be24c1200ae1210efa9530e541a72e47e9ec5610b24790e8cd2f165145f4")
            << MonitorRelease::Sections;
    }

    void systemMonitorUpgradePreservesPreferences()
    {
        QFETCH(QString, digest);
        QFETCH(MonitorRelease, release);
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const auto live = catalog();
        ComponentStore store(paths);
        const auto id = QString::fromLatin1(Components::systemMonitorComponentId);
        const auto first = QStringLiteral("4d1889a8-e26e-4f00-a31f-ccf9d6bfa8f3");
        const auto second = QStringLiteral("b5e1782d-580c-424f-9094-1282456f73c7");
        auto previous = protectedDefaultConfiguration();
        previous.revision = 12;
        previous.components.insert(id, {
            .packageDigest = digest,
            .enabled = true,
        });
        QJsonObject legacy {
            {QStringLiteral("metrics"), QStringLiteral("memory")},
            {QStringLiteral("display"), QStringLiteral("usage")},
            {QStringLiteral("layout"), QStringLiteral("stacked")},
            {QStringLiteral("order"), QStringLiteral("value-first")},
            {QStringLiteral("stackAlignment"), QStringLiteral("right")},
            {QStringLiteral("emphasis"), QStringLiteral("value")},
            {QStringLiteral("refresh"), QStringLiteral("5s")},
            {QStringLiteral("showGraphs"), false},
        };
        if (release >= MonitorRelease::Cpu) {
            legacy.insert(QStringLiteral("showTemperature"), false);
            legacy.insert(QStringLiteral("showFrequency"), true);
            legacy.insert(QStringLiteral("showCores"), false);
            legacy.insert(QStringLiteral("showVirtualMachines"), true);
        }
        if (release >= MonitorRelease::Gpu) {
            legacy.insert(QStringLiteral("metrics"), QStringLiteral("all"));
            legacy.insert(QStringLiteral("showGpu"), false);
            legacy.insert(QStringLiteral("gpuDevice"), QStringLiteral("0000:03:00.0"));
        }
        if (release >= MonitorRelease::Memory)
            legacy.insert(QStringLiteral("showMemoryDetails"), false);
        if (release >= MonitorRelease::Storage) {
            legacy.insert(QStringLiteral("showStorage"), false);
            legacy.insert(QStringLiteral("storageDevice"), QStringLiteral("nvme1n1"));
        }
        if (release >= MonitorRelease::Health) {
            legacy.insert(QStringLiteral("showDriveHealth"), false);
            legacy.insert(QStringLiteral("driveWarnings"), false);
            legacy.insert(QStringLiteral("driveTemperature"), QStringLiteral("90"));
        }
        if (release >= MonitorRelease::Sensors) {
            legacy.insert(QStringLiteral("showSensors"), false);
            legacy.insert(QStringLiteral("sensorTemperature"), QStringLiteral("80"));
            legacy.insert(QStringLiteral("sensorFanMinimum"), QStringLiteral("300"));
            legacy.insert(QStringLiteral("sensorOverrides"),
                          QStringLiteral(R"({"0123456789abcdef0123456789abcdef":{"name":"Pump"}})"));
        }
        if (release >= MonitorRelease::Applications) {
            legacy.insert(QStringLiteral("showApplications"), false);
            legacy.insert(QStringLiteral("applicationSort"), QStringLiteral("memory"));
            legacy.insert(QStringLiteral("applicationLimit"), QStringLiteral("10"));
        }
        if (release >= MonitorRelease::Sections) {
            legacy.insert(QStringLiteral("showCpu"), false);
            legacy.insert(QStringLiteral("showMemory"), true);
            legacy.insert(QStringLiteral("sectionOrder"),
                          QStringLiteral("gpu,storage,memory,cpu,virtualMachines,sensors,applications"));
            legacy.insert(QStringLiteral("expandedSections"), QStringLiteral("memory,storage"));
            QCOMPARE(legacy.size(), 31);
        }
        previous.instances.insert(first, {.componentId = id, .enabled = true, .settings = legacy});
        previous.instances.insert(second, {.componentId = id, .enabled = false});
        previous.bars[mainLayoutId].start.prepend(first);
        previous.bars[mainLayoutId].end.append(second);

        // New controls must never come from a package that did not define them.
        const auto defaults = Components::systemMonitorWidgetDefaults();
        for (const auto &key : defaults.keys()) {
            if (legacy.contains(key))
                continue;
            auto malformed = previous;
            malformed.instances[second].settings.insert(key, defaults.value(key));
            QVERIFY(!store.migrate(malformed, live).changed);
        }
        for (const auto *newDisplay : {"graph", "graph-percent"}) {
            auto malformed = previous;
            malformed.instances[second].settings.insert(QStringLiteral("display"), QString::fromLatin1(newDisplay));
            QVERIFY(!store.migrate(malformed, live).changed);
        }
        for (const auto *newMetric : {"gpu", "all"}) {
            auto malformed = previous;
            malformed.instances[second].settings.insert(QStringLiteral("metrics"), QString::fromLatin1(newMetric));
            QCOMPARE(store.migrate(malformed, live).changed, release >= MonitorRelease::Gpu);
        }
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        auto expected = previous;
        ++expected.revision;
        expected.components[id].packageDigest = live.entries.value(id).packageDigest;
        expected.instances[second].settings = Components::systemMonitorWidgetDefaults();
        for (const auto &key : expected.instances[second].settings.keys()) {
            if (!legacy.contains(key))
                expected.instances[first].settings.insert(key, expected.instances[second].settings.value(key));
        }
        const auto loaded = store.load(live);
        QVERIFY2(loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QVERIFY(store.recognizesMigration(previous, expected, live));
        QCOMPARE(store.load(live).state, expected);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), Components::serializeComponentConfiguration(expected));
    }

    void systemMonitorLayoutsPersistAndResetIndependently()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const auto live = catalog();
        ComponentStore store(paths);
        const auto initial = store.load(live);
        QVERIFY(initial.available && initial.writable);

        const auto id = QString::fromLatin1(Components::systemMonitorComponentId);
        const auto first = QStringLiteral("4d1889a8-e26e-4f00-a31f-ccf9d6bfa8f3");
        const auto second = QStringLiteral("b5e1782d-580c-424f-9094-1282456f73c7");
        auto left = Components::systemMonitorWidgetDefaults();
        left[QStringLiteral("display")] = QStringLiteral("graph-percent");
        left[QStringLiteral("graphWidth")] = QStringLiteral("80");
        left[QStringLiteral("graphHistory")] = QStringLiteral("60");
        left[QStringLiteral("showGraphs")] = false;
        left[QStringLiteral("showCpu")] = false;
        left[QStringLiteral("sectionOrder")] = QStringLiteral("gpu,storage,memory,cpu,virtualMachines,sensors,applications");
        left[QStringLiteral("expandedSections")] = QStringLiteral("gpu,cpu");
        auto right = Components::systemMonitorWidgetDefaults();
        right[QStringLiteral("display")] = QStringLiteral("graph");
        right[QStringLiteral("graphWidth")] = QStringLiteral("32");
        right[QStringLiteral("graphHistory")] = QStringLiteral("15");
        right[QStringLiteral("showMemory")] = false;
        right[QStringLiteral("sectionOrder")] = QStringLiteral("applications,cpu,memory,storage,sensors,gpu,virtualMachines");
        right[QStringLiteral("expandedSections")] = QStringLiteral("");

        auto custom = initial.state;
        ++custom.revision;
        custom.components.insert(id, {.packageDigest = live.entries.value(id).packageDigest, .enabled = true});
        custom.instances.insert(first, {.componentId = id, .enabled = true, .settings = left});
        custom.instances.insert(second, {.componentId = id, .enabled = true, .settings = right});
        custom.bars[mainLayoutId].start.prepend(first);
        custom.bars[mainLayoutId].end.append(second);
        QString error;
        QVERIFY2(store.persist(initial.state, custom, error), qPrintable(error));
        QCOMPARE(ComponentStore(paths).load(live).state, custom);

        auto reset = custom;
        ++reset.revision;
        reset.instances[first].settings = Components::systemMonitorWidgetDefaults();
        QVERIFY2(store.persist(custom, reset, error), qPrintable(error));
        const auto reloaded = ComponentStore(paths).load(live);
        QVERIFY2(reloaded.writable, qPrintable(reloaded.error));
        QCOMPARE(reloaded.state, reset);
        QCOMPARE(reloaded.state.instances.value(second).settings, right);
    }

    void powerUpgradePreservesPlacementsAndPreferences()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const auto live = catalog();
        ComponentStore store(paths);
        auto previous = protectedDefaultConfiguration();
        previous.revision = 12;
        previous.components[powerId].packageDigest = QStringLiteral("1409921ebfd26e0b0b88966cad8b4a8eb639937af49c6478cc5216971ef9cb78");
        previous.components[powerId].enabled = false;
        auto &first = previous.instances[powerInstanceId];
        first.settings.remove(QStringLiteral("showHibernate"));
        first.settings.insert(QStringLiteral("showSuspend"), false);
        first.enabled = false;
        const QString secondId = QStringLiteral("e738950f-0a98-4c63-b47d-95a745d9749c");
        auto second = first;
        second.enabled = true;
        second.settings.insert(QStringLiteral("confirmActions"), false);
        previous.instances.insert(secondId, second);
        previous.bars[mainLayoutId].start.prepend(secondId);
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        auto expected = previous;
        expected.components[powerId].packageDigest = live.entries.value(powerId).packageDigest;
        expected.instances[powerInstanceId].settings.insert(QStringLiteral("showHibernate"), true);
        expected.instances[secondId].settings.insert(QStringLiteral("showHibernate"), true);
        ++expected.revision;
        const auto loaded = store.load(live);
        QVERIFY2(loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QVERIFY(store.recognizesMigration(previous, expected, live));
        QCOMPARE(store.load(live).state, expected);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), Components::serializeComponentConfiguration(expected));
    }

    void iconWidgetUpgradeRequiresExactReviewedInputs_data()
    {
        QTest::addColumn<QString>("componentId");
        QTest::addColumn<QString>("scenario");
        for (const auto *scenario : {"unknown-source", "unknown-target", "user-origin", "unsupported", "requested",
                                     "old-grant", "component-settings", "instance-settings", "exhausted-revision"}) {
            QTest::addRow("network-%s", scenario) << networkId << QString::fromLatin1(scenario);
            QTest::addRow("bluetooth-%s", scenario) << bluetoothId << QString::fromLatin1(scenario);
        }
    }

    void iconWidgetUpgradeRequiresExactReviewedInputs()
    {
        QFETCH(QString, componentId);
        QFETCH(QString, scenario);
        const auto &instanceId = componentId == bluetoothId ? bluetoothInstanceId : networkInstanceId;
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        const ComponentStore store(paths);
        auto previous = protectedDefaultConfiguration();
        auto live = catalog();
        previous.instances[instanceId].settings = {};
        auto &old = previous.components[componentId];
        auto &target = live.entries[componentId];
        old.packageDigest = componentId == bluetoothId ? bluetoothIconDigest
            : QStringLiteral("721efd23e15d27a306d91d6ebb8f3444ae24a15ce9ed7e7c39b55d4531cc74cb");
        if (scenario == u"unknown-source") old.packageDigest.fill(QLatin1Char('1'), 64);
        if (scenario == u"unknown-target") target.packageDigest.fill(QLatin1Char('2'), 64);
        if (scenario == u"user-origin") target.origin = Components::ComponentOrigin::User;
        if (scenario == u"unsupported") target.activationSupported = false;
        if (scenario == u"requested") target.requestedCapabilities.insert(QStringLiteral("network"));
        if (scenario == u"old-grant") old.grantedCapabilities.append(QStringLiteral("network"));
        if (scenario == u"component-settings") old.settings.insert(QStringLiteral("custom"), true);
        if (scenario == u"instance-settings") previous.instances[instanceId].settings.insert(QStringLiteral("custom"), true);
        if (scenario == u"exhausted-revision") previous.revision = std::numeric_limits<quint64>::max();
        const auto result = store.migrate(previous, live);
        QVERIFY(!result.changed);
        QCOMPARE(result.state, previous);
        QVERIFY(!QFileInfo::exists(paths.activeFile));
        QVERIFY(!QFileInfo::exists(paths.recoveryFile));
    }

    void statusWidgetUpgradeRespectsExistingChoices_data()
    {
        QTest::addColumn<QString>("componentId");
        QTest::addColumn<QString>("scenario");
        for (const auto *name : {"stock", "reordered", "custom-settings", "disabled-bell",
                                 "disabled-widget", "named-output", "different-bar", "removed",
                                 "disabled-component", "disabled-instance", "moved", "occupied-id",
                                 "exhausted-revision", "unknown-digest", "unsupported"}) {
            QTest::addRow("tray-%s", name) << trayId << QString::fromLatin1(name);
            QTest::addRow("audio-%s", name) << audioId << QString::fromLatin1(name);
            QTest::addRow("microphone-%s", name) << microphoneId << QString::fromLatin1(name);
            QTest::addRow("network-%s", name) << networkId << QString::fromLatin1(name);
            QTest::addRow("media-%s", name) << mediaId << QString::fromLatin1(name);
            QTest::addRow("bluetooth-%s", name) << bluetoothId << QString::fromLatin1(name);
            QTest::addRow("power-%s", name) << powerId << QString::fromLatin1(name);
        }
        QTest::newRow("audio-disabled-tray") << audioId << QStringLiteral("disabled-tray");
        QTest::newRow("microphone-disabled-audio") << microphoneId << QStringLiteral("disabled-audio");
        QTest::newRow("network-disabled-audio") << networkId << QStringLiteral("disabled-audio");
        QTest::newRow("microphone-moved-audio") << microphoneId << QStringLiteral("moved-audio");
        QTest::newRow("media-custom-end") << mediaId << QStringLiteral("custom-end");
        QTest::newRow("media-custom-bluetooth") << mediaId << QStringLiteral("custom-bluetooth");
        QTest::newRow("audio-custom-end") << audioId << QStringLiteral("custom-end");
    }

    void statusWidgetUpgradeRespectsExistingChoices()
    {
        QFETCH(QString, componentId);
        QFETCH(QString, scenario);
        const auto &widgetId = componentId == trayId ? trayInstanceId
            : componentId == audioId ? audioInstanceId
            : componentId == microphoneId ? microphoneInstanceId
            : componentId == networkId ? networkInstanceId
            : componentId == powerId ? powerInstanceId
            : componentId == mediaId ? mediaInstanceId : bluetoothInstanceId;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        auto previous = componentId == trayId ? preTrayConfiguration()
            : componentId == audioId ? preAudioConfiguration()
            : componentId == microphoneId ? preMicrophoneConfiguration()
            : componentId == networkId ? preNetworkConfiguration()
            : componentId == powerId ? prePowerConfiguration()
            : componentId == mediaId ? preMediaConfiguration() : preBluetoothConfiguration();
        previous.revision = 23;
        auto live = catalog();
        if (scenario == QStringLiteral("disabled-audio")) {
            previous.components[audioId].enabled = false;
        } else if (scenario == QStringLiteral("moved-audio")) {
            previous.bars[mainLayoutId].end.removeAll(audioInstanceId);
            previous.bars[mainLayoutId].center.prepend(audioInstanceId);
        } else if (scenario == QStringLiteral("disabled-tray")) {
            previous.components[trayId].enabled = false;
        } else if (scenario == QStringLiteral("custom-bluetooth")) {
            previous.instances[bluetoothInstanceId].settings.insert(QStringLiteral("display"), QStringLiteral("count"));
        } else if (scenario == QStringLiteral("custom-end")) {
            previous.bars[mainLayoutId].end.swapItemsAt(0, 1);
        } else if (scenario == QStringLiteral("reordered")) {
            previous.bars[mainLayoutId].start.swapItemsAt(0, 1);
        } else if (scenario == QStringLiteral("custom-settings")) {
            previous.instances[workspaceInstanceId].settings.insert(QStringLiteral("occupiedOnly"), true);
        } else if (scenario == QStringLiteral("disabled-bell")) {
            previous.instances[bellInstanceId].enabled = false;
        } else if (scenario == QStringLiteral("disabled-widget")) {
            previous.components[timeId].enabled = false;
        } else if (scenario == QStringLiteral("named-output")) {
            previous.bars[mainLayoutId].outputs = {
                .mode = QStringLiteral("named"), .names = {QStringLiteral("DP-1")},
            };
        } else if (scenario == QStringLiteral("different-bar")) {
            previous.bars.insert(QStringLiteral("custom"), previous.bars.take(mainLayoutId));
        } else if (scenario == QStringLiteral("removed")) {
            previous.components.insert(componentId, protectedDefaultConfiguration().components.value(componentId));
        } else if (scenario == QStringLiteral("disabled-component")) {
            addDormantWidget(previous, componentId, widgetId);
        } else if (scenario == QStringLiteral("disabled-instance")) {
            addDormantWidget(previous, componentId, widgetId);
            previous.components[componentId].enabled = true;
            previous.instances[widgetId].enabled = false;
        } else if (scenario == QStringLiteral("moved")) {
            addDormantWidget(previous, componentId, widgetId);
            previous.components[componentId].enabled = true;
            auto &bar = previous.bars[mainLayoutId];
            (componentId == mediaId ? bar.start : bar.end).removeAll(widgetId);
            bar.start.prepend(widgetId);
        } else if (scenario == QStringLiteral("occupied-id")) {
            previous.instances.insert(widgetId, previous.instances.take(bellInstanceId));
            auto &end = previous.bars[mainLayoutId].end;
            const auto bellIndex = end.indexOf(bellInstanceId);
            QVERIFY(bellIndex >= 0);
            end[bellIndex] = widgetId;
        } else if (scenario == QStringLiteral("exhausted-revision")) {
            previous.revision = std::numeric_limits<quint64>::max();
        } else if (scenario == QStringLiteral("unknown-digest")) {
            live.entries[componentId].packageDigest = QString(64, QLatin1Char('e'));
        } else if (scenario == QStringLiteral("unsupported")) {
            live.entries[componentId].activationSupported = false;
        }

        auto expected = previous;
        if (scenario == QStringLiteral("stock")) {
            expected = protectedDefaultConfiguration();
            expected.revision = previous.revision + 1;
        } else if (scenario == QStringLiteral("reordered") || scenario == QStringLiteral("custom-settings")
                   || scenario == QStringLiteral("disabled-bell") || scenario == QStringLiteral("disabled-widget")
                   || scenario == QStringLiteral("disabled-tray") || scenario == QStringLiteral("custom-end")
                   || scenario == QStringLiteral("disabled-audio") || scenario == QStringLiteral("moved-audio")
                   || scenario == QStringLiteral("custom-bluetooth") || scenario == QStringLiteral("named-output")) {
            addDormantWidget(expected, componentId, widgetId);
            ++expected.revision;
        }
        // Later widgets are available to enable even when an older migration
        // preserves an intentionally removed or customized predecessor.
        if (componentId != mediaId && scenario != QStringLiteral("stock")
            && expected.bars.contains(mainLayoutId)
            && previous.revision < std::numeric_limits<quint64>::max()) {
            if (componentId == trayId)
                addDormantWidget(expected, audioId, audioInstanceId);
            if (componentId == trayId || componentId == audioId)
                addDormantWidget(expected, microphoneId, microphoneInstanceId);
            if (componentId == trayId || componentId == audioId || componentId == microphoneId)
                addDormantWidget(expected, networkId, networkInstanceId);
            if (componentId != powerId && componentId != bluetoothId)
                addDormantWidget(expected, powerId, powerInstanceId);
            if (componentId != bluetoothId)
                addDormantWidget(expected, bluetoothId, bluetoothInstanceId);
            addDormantWidget(expected, mediaId, mediaInstanceId);
            expected.revision = previous.revision + 1;
        }
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        const ComponentStore store(paths);
        const auto loaded = store.load(live);
        QVERIFY2(loaded.available && loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.loadState, ComponentLoadState::Normal);
        QCOMPARE(loaded.state, expected);
        QCOMPARE(store.recognizesMigration(previous, expected, live), expected != previous);
        QCOMPARE(store.load(live).state, expected);
        const auto expectedBytes = Components::serializeComponentConfiguration(expected);
        QCOMPARE(Tests::readBytes(paths.activeFile), expectedBytes);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), expectedBytes);
    }

    void timeIntroductionPreservesCustomStateAndDisabledTime()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        auto previous = protectedDefaultConfiguration();
        previous.components.remove(timeId);
        previous.instances.remove(timeInstanceId);
        previous.bars[mainLayoutId].center = {workspaceInstanceId};
        previous.bars[mainLayoutId].start = {launcherInstanceId, mediaInstanceId};
        previous.components[workspaceId].enabled = false;
        previous.instances[workspaceInstanceId].settings.insert(
            QStringLiteral("showNames"), true
        );
        previous.bars[mainLayoutId].outputs = {
            .mode = QStringLiteral("named"),
            .names = {QStringLiteral("DP-4")},
        };
        previous.revision = 41;
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        auto expected = previous;
        const auto defaults = protectedDefaultConfiguration();
        expected.components.insert(timeId, defaults.components.value(timeId));
        expected.instances.insert(timeInstanceId, defaults.instances.value(timeInstanceId));
        expected.bars[mainLayoutId].center.append(timeInstanceId);
        expected.revision = 42;
        QCOMPARE(loaded.state, expected);
        QCOMPARE(ComponentStore(paths).load(catalog()).state, expected);

        auto disabled = expected;
        disabled.components[timeId].enabled = false;
        disabled.instances[timeInstanceId].settings = Components::legacyTimeSettings();
        ++disabled.revision;
        QString error;
        QVERIFY2(ComponentStore(paths).persist(expected, disabled, error), qPrintable(error));
        QCOMPARE(ComponentStore(paths).load(catalog()).state, disabled);
    }

    void timeIntroductionLeavesCustomLayoutWithoutMainUnchanged()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(directory.path(), defaultsFile());
        auto previous = protectedDefaultConfiguration();
        previous.components.remove(timeId);
        previous.instances.remove(timeInstanceId);
        previous.bars[mainLayoutId].center.removeAll(timeInstanceId);
        previous.bars.insert(QStringLiteral("custom"), previous.bars.take(mainLayoutId));
        previous.revision = 41;
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        QCOMPARE(loaded.loadState, ComponentLoadState::Normal);
        QCOMPARE(loaded.state, previous);
        QCOMPARE(Tests::readBytes(paths.activeFile), bytes);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), bytes);
    }

    void workspaceMigrationDoesNotInjectLauncherIntoExistingLayout()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        auto previous = previousWorkspaceConfiguration(
            QStringLiteral("names")
        );
        previous.revision = 17;
        const auto previousBytes =
            Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, previousBytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, previousBytes));

        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        QVERIFY(loaded.writable);
        QCOMPARE(loaded.state.revision, quint64(18));
        QVERIFY(!loaded.state.components.contains(launcherId));
        QVERIFY(!loaded.state.instances.contains(launcherInstanceId));
        QCOMPARE(
            loaded.state.bars.value(mainLayoutId).start,
            QStringList({workspaceInstanceId, mediaInstanceId})
        );
        const auto workspaceSettings =
            loaded.state.instances.value(workspaceInstanceId).settings;
        QCOMPARE(
            workspaceSettings.value(
                QStringLiteral("showIdentifiers")
            ).toBool(),
            true
        );
        QCOMPARE(
            workspaceSettings.value(QStringLiteral("showNames")).toBool(),
            true
        );
    }

    void recoversDamagedActiveFromLastGood()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        const ComponentStore store(paths);
        const auto initial = store.load(catalog());
        QVERIFY(initial.available);
        auto next = initial.state;
        next.revision = 4;
        next.instances[workspaceInstanceId].settings.insert(
            QStringLiteral("occupiedOnly"), true
        );
        QString error;
        QVERIFY2(store.persist(initial.state, next, error), qPrintable(error));
        QVERIFY(Tests::writeBytes(paths.activeFile, QByteArrayLiteral("broken\n")));

        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        QVERIFY(loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Recovered);
        QCOMPARE(loaded.state, next);
        QCOMPARE(
            Tests::readBytes(paths.activeFile),
            Tests::readBytes(paths.recoveryFile)
        );
    }

    void preservesUnsupportedActiveBytes()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        QVERIFY(ComponentStore(paths).load(catalog()).available);
        const QByteArray future(
            "{\"formatVersion\":2,\"revision\":\"8\","
            "\"components\":{},\"instances\":{},"
            "\"layouts\":{\"bars\":{},\"desktops\":{}}}\n"
        );
        QVERIFY(Tests::writeBytes(paths.activeFile, future));
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY(!loaded.available);
        QVERIFY(!loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Unsupported);
        QCOMPARE(Tests::readBytes(paths.activeFile), future);
    }

    void validActiveAndFutureRecoveryIsReadableOnly()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        const auto initial = ComponentStore(paths).load(catalog());
        QVERIFY(initial.available);
        const auto active = Tests::readBytes(paths.activeFile);
        const QByteArray future(
            "{\"formatVersion\":2,\"revision\":\"8\","
            "\"components\":{},\"instances\":{},"
            "\"layouts\":{\"bars\":{},\"desktops\":{}}}\n"
        );
        QVERIFY(Tests::writeBytes(paths.recoveryFile, future));
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY(loaded.available);
        QVERIFY(!loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Unsupported);
        QCOMPARE(Tests::readBytes(paths.activeFile), active);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), future);
    }

    void validActiveRepairsOrdinaryRecoveryDamage_data()
    {
        QTest::addColumn<QString>("damage");
        QTest::newRow("missing") << QStringLiteral("missing");
        QTest::newRow("damaged") << QStringLiteral("damaged");
        QTest::newRow("mismatched") << QStringLiteral("mismatched");
    }

    void validActiveRepairsOrdinaryRecoveryDamage()
    {
        QFETCH(QString, damage);
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        const auto initial = ComponentStore(paths).load(catalog());
        QVERIFY(initial.available);
        const auto active = Tests::readBytes(paths.activeFile);
        if (damage == QStringLiteral("missing")) {
            QVERIFY(QFile::remove(paths.recoveryFile));
        } else if (damage == QStringLiteral("damaged")) {
            QVERIFY(Tests::writeBytes(paths.recoveryFile, QByteArrayLiteral("bad\n")));
        } else {
            auto other = initial.state;
            other.revision = 9;
            QVERIFY(Tests::writeBytes(
                paths.recoveryFile,
                Components::serializeComponentConfiguration(other)
            ));
        }
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        QVERIFY(loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Normal);
        QCOMPARE(Tests::readBytes(paths.activeFile), active);
        QCOMPARE(Tests::readBytes(paths.recoveryFile), active);
    }

    void boundsPersistedFileRead()
    {
        QTemporaryDir directory;
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        QVERIFY(Tests::writeBytes(
            paths.activeFile,
            QByteArray(Components::maximumComponentConfigurationBytes + 1, 'x')
        ));
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        QCOMPARE(loaded.loadState, ComponentLoadState::Defaulted);
    }

    void exposesValidActiveWhenRecoveryRepairFails()
    {
        QTemporaryDir directory;
        const auto initialPaths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        const auto initial = ComponentStore(initialPaths).load(catalog());
        QVERIFY(initial.available);
        QVERIFY(QFile::remove(initialPaths.recoveryFile));

        const auto stateDirectory = QFileInfo(
            initialPaths.recoveryFile
        ).absolutePath();
        const auto held = stateDirectory + QStringLiteral(".held");
        QVERIFY(QDir().rename(stateDirectory, held));
        QFile blocker(stateDirectory);
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();

        const auto loaded = ComponentStore(initialPaths).load(catalog());
        QVERIFY(loaded.available);
        QVERIFY(!loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Unavailable);
        QCOMPARE(loaded.state, initial.state);
    }

    void rejectsFifoSnapshotWithoutBlocking()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        QVERIFY(createFifo(paths.activeFile));

        QElapsedTimer timer;
        timer.start();
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY(timer.elapsed() < 1000);
        QVERIFY(!loaded.available);
        QVERIFY(!loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Unavailable);
        QVERIFY(loaded.error.contains(QStringLiteral("regular file")));
    }

    void fifoRecoveryLeavesValidActiveReadableOnlyWithoutBlocking()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        const auto initial = ComponentStore(paths).load(catalog());
        QVERIFY2(initial.available, qPrintable(initial.error));
        QVERIFY(QFile::remove(paths.recoveryFile));
        QVERIFY(createFifo(paths.recoveryFile));

        QElapsedTimer timer;
        timer.start();
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY(timer.elapsed() < 1000);
        QVERIFY(loaded.available);
        QVERIFY(!loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Unavailable);
        QCOMPARE(loaded.state, initial.state);
    }

    void rejectsSymlinkedProtectedDefaultsWithoutFollowingThem()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto linkedDefaults = directory.path()
            + QStringLiteral("/linked-defaults.json");
        QVERIFY(createSymlink(defaultsFile(), linkedDefaults));
        const auto paths = Tests::componentPathsFor(
            directory.path() + QStringLiteral("/state"),
            linkedDefaults
        );

        QElapsedTimer timer;
        timer.start();
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY(timer.elapsed() < 1000);
        QVERIFY(!loaded.available);
        QVERIFY(!loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Unavailable);
        QVERIFY(!loaded.error.isEmpty());
    }

    void rejectsTamperedProtectedDefault()
    {
        QTemporaryDir directory;
        const auto tampered = directory.path() + QStringLiteral("/defaults.json");
        auto root = QJsonDocument::fromJson(
            Tests::readBytes(defaultsFile())
        ).object();
        auto components = root.value(QStringLiteral("components")).toObject();
        const auto id = components.begin().key();
        auto desired = components.value(id).toObject();
        desired.insert(QStringLiteral("enabled"), false);
        components.insert(id, desired);
        root.insert(QStringLiteral("components"), components);
        QVERIFY(Tests::writeBytes(
            tampered,
            QJsonDocument(root).toJson(QJsonDocument::Compact)
        ));
        const auto paths = Tests::componentPathsFor(directory.path(), tampered);
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY(!loaded.available);
        QCOMPARE(loaded.loadState, ComponentLoadState::Unavailable);
    }

    void migratesEveryKnownLabelModeAndPreservesComposition()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        auto previous = previousWorkspaceConfiguration();
        previous.revision = 41;
        previous.components[workspaceId].enabled = false;

        const auto numbersId = QString::fromLatin1(
            Components::workspaceSwitcherDefaultInstanceId
        );
        previous.instances[numbersId].enabled = false;
        previous.instances[numbersId].settings = previousWorkspaceSettings(
            QStringLiteral("numbers"), true, 5, true,
            QStringLiteral("reversed")
        );
        const auto compactId = QStringLiteral(
            "11111111-1111-4111-8111-111111111111"
        );
        previous.instances.insert(compactId, {
            .componentId = workspaceId,
            .enabled = true,
            .settings = previousWorkspaceSettings(
                QStringLiteral("compact"), false, 2, false,
                QStringLiteral("normal")
            ),
        });
        const auto namesId = QStringLiteral(
            "22222222-2222-4222-8222-222222222222"
        );
        previous.instances.insert(namesId, {
            .componentId = workspaceId,
            .enabled = true,
            .settings = previousWorkspaceSettings(
                QStringLiteral("names"), true, 4, true
            ),
        });

        const auto dormantId = QStringLiteral("org.example.retained");
        const auto dormantInstanceId = QStringLiteral(
            "33333333-3333-4333-8333-333333333333"
        );
        previous.components.insert(dormantId, {
            .packageDigest = QString(64, QLatin1Char('b')),
            .enabled = true,
            .grantedCapabilities = {QStringLiteral("org.example.read")},
            .settings = {{QStringLiteral("retained"), true}},
        });
        previous.instances.insert(dormantInstanceId, {
            .componentId = dormantId,
            .enabled = false,
            .settings = {{QStringLiteral("value"), QStringLiteral("kept")}},
        });
        previous.bars[QStringLiteral("main")].start = {numbersId, mediaInstanceId};
        previous.bars[QStringLiteral("main")].center = {compactId, timeInstanceId};
        previous.bars[QStringLiteral("main")].end = {
            namesId, dormantInstanceId, trayInstanceId, networkInstanceId, bluetoothInstanceId, audioInstanceId, microphoneInstanceId, powerInstanceId,
        };

        const auto bytes = Components::serializeComponentConfiguration(
            previous
        );
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));

        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        QVERIFY(loaded.writable);
        QCOMPARE(loaded.loadState, ComponentLoadState::Normal);
        QCOMPARE(loaded.state.revision, quint64(42));
        QCOMPARE(
            loaded.state.components.value(workspaceId).packageDigest,
            catalog().entries.value(workspaceId).packageDigest
        );
        QCOMPARE(loaded.state.components.value(workspaceId).enabled, false);
        QCOMPARE(loaded.state.instances.value(numbersId).enabled, false);
        QCOMPARE(loaded.state.instances.value(numbersId).settings, QJsonObject({
            {QStringLiteral("showIdentifiers"), true},
            {QStringLiteral("showNames"), false},
            {QStringLiteral("showApplications"), true},
            {QStringLiteral("maximumApplications"), 5},
            {QStringLiteral("occupiedOnly"), true},
            {QStringLiteral("scrollMode"), QStringLiteral("reversed")},
        }));
        QCOMPARE(loaded.state.instances.value(compactId).settings, QJsonObject({
            {QStringLiteral("showIdentifiers"), false},
            {QStringLiteral("showNames"), false},
            {QStringLiteral("showApplications"), false},
            {QStringLiteral("maximumApplications"), 2},
            {QStringLiteral("occupiedOnly"), false},
            {QStringLiteral("scrollMode"), QStringLiteral("normal")},
        }));
        QCOMPARE(loaded.state.instances.value(namesId).settings, QJsonObject({
            {QStringLiteral("showIdentifiers"), true},
            {QStringLiteral("showNames"), true},
            {QStringLiteral("showApplications"), true},
            {QStringLiteral("maximumApplications"), 4},
            {QStringLiteral("occupiedOnly"), true},
            {QStringLiteral("scrollMode"), QStringLiteral("disabled")},
        }));
        QCOMPARE(
            loaded.state.components.value(dormantId),
            previous.components.value(dormantId)
        );
        QCOMPARE(
            loaded.state.instances.value(dormantInstanceId),
            previous.instances.value(dormantInstanceId)
        );
        QCOMPARE(loaded.state.bars, previous.bars);
        QCOMPARE(
            Tests::readBytes(paths.activeFile),
            Tests::readBytes(paths.recoveryFile)
        );

        const auto restarted = ComponentStore(paths).load(catalog());
        QVERIFY2(restarted.available, qPrintable(restarted.error));
        QCOMPARE(restarted.state, loaded.state);
        QCOMPARE(restarted.state.revision, quint64(42));
    }

    void migrationIsRecoveryFirstAndCompletesPartialCommit()
    {
        auto previous = previousWorkspaceConfiguration(
            QStringLiteral("compact")
        );
        previous.revision = 8;
        QStringList writes;
        const ComponentPaths injectedPaths{
            .activeFile = QStringLiteral("active"),
            .recoveryFile = QStringLiteral("recovery"),
            .defaultsFile = QStringLiteral("defaults"),
        };
        ComponentStore injected(
            injectedPaths,
            [&writes](
                const QString &path,
                const Components::ComponentConfiguration &,
                QString &error
            ) {
                writes.append(path);
                if (path == QStringLiteral("active")) {
                    error = QStringLiteral("injected active failure");
                    return false;
                }
                return true;
            }
        );
        const auto interrupted = injected.migrate(previous, catalog());
        QVERIFY(interrupted.changed);
        QVERIFY(!interrupted.writable);
        QCOMPARE(
            writes,
            QStringList({QStringLiteral("recovery"), QStringLiteral("active")})
        );
        QCOMPARE(interrupted.state.revision, quint64(9));

        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        QVERIFY(Tests::writeBytes(
            paths.activeFile,
            Components::serializeComponentConfiguration(previous)
        ));
        QVERIFY(Tests::writeBytes(
            paths.recoveryFile,
            Components::serializeComponentConfiguration(interrupted.state)
        ));

        const auto completed = ComponentStore(paths).load(catalog());
        QVERIFY2(completed.available, qPrintable(completed.error));
        QVERIFY(completed.writable);
        QCOMPARE(completed.state, interrupted.state);
        QCOMPARE(completed.state.revision, quint64(9));
        QCOMPARE(
            Tests::readBytes(paths.activeFile),
            Tests::readBytes(paths.recoveryFile)
        );
        const auto restarted = ComponentStore(paths).load(catalog());
        QCOMPARE(restarted.state, completed.state);
        QCOMPARE(restarted.state.revision, quint64(9));

        QVERIFY(Tests::writeBytes(
            paths.activeFile,
            Components::serializeComponentConfiguration(interrupted.state)
        ));
        QVERIFY(Tests::writeBytes(
            paths.recoveryFile,
            Components::serializeComponentConfiguration(previous)
        ));
        const auto inversePartial = ComponentStore(paths).load(catalog());
        QVERIFY2(inversePartial.available, qPrintable(inversePartial.error));
        QVERIFY(inversePartial.writable);
        QCOMPARE(inversePartial.state, interrupted.state);
        QCOMPARE(inversePartial.state.revision, quint64(9));
        QCOMPARE(
            Tests::readBytes(paths.activeFile),
            Tests::readBytes(paths.recoveryFile)
        );
    }

    void migrationRequiresDurableRecoveryBeforePublication()
    {
        auto previous = previousWorkspaceConfiguration(
            QStringLiteral("names")
        );
        previous.revision = 3;
        int writes = 0;
        ComponentStore store(
            {
                .activeFile = QStringLiteral("active"),
                .recoveryFile = QStringLiteral("recovery"),
                .defaultsFile = QStringLiteral("defaults"),
            },
            [&writes](
                const QString &,
                const Components::ComponentConfiguration &,
                QString &error
            ) {
                ++writes;
                error = QStringLiteral("injected recovery failure");
                return false;
            }
        );
        const auto failed = store.migrate(previous, catalog());
        QVERIFY(!failed.changed);
        QVERIFY(!failed.writable);
        QCOMPARE(failed.state, previous);
        QCOMPARE(writes, 1);
    }

    void refusesUnknownMalformedAndExhaustedMigrationInputs()
    {
        QVector<Components::ComponentConfiguration> candidates;
        auto unknown = previousWorkspaceConfiguration();
        unknown.components[workspaceId].packageDigest = QString(
            64, QLatin1Char('c')
        );
        candidates.append(unknown);

        auto malformed = previousWorkspaceConfiguration();
        malformed.instances[workspaceInstanceId].settings.insert(
            QStringLiteral("labelMode"), QStringLiteral("icons")
        );
        candidates.append(malformed);

        auto exhausted = previousWorkspaceConfiguration();
        exhausted.revision = std::numeric_limits<quint64>::max();
        candidates.append(exhausted);

        for (const auto &candidate : candidates) {
            int writes = 0;
            ComponentStore store(
                {
                    .activeFile = QStringLiteral("active"),
                    .recoveryFile = QStringLiteral("recovery"),
                    .defaultsFile = QStringLiteral("defaults"),
                },
                [&writes](
                    const QString &,
                    const Components::ComponentConfiguration &,
                    QString &
                ) {
                    ++writes;
                    return true;
                }
            );
            const auto ignored = store.migrate(candidate, catalog());
            QVERIFY(!ignored.changed);
            QVERIFY(ignored.writable);
            QCOMPARE(ignored.state, candidate);
            QCOMPARE(writes, 0);
        }

        int wrongTargetWrites = 0;
        auto wrongTargetCatalog = catalog();
        wrongTargetCatalog.entries[workspaceId].packageDigest = QString(
            64, QLatin1Char('e')
        );
        ComponentStore wrongTargetStore(
            {
                .activeFile = QStringLiteral("active"),
                .recoveryFile = QStringLiteral("recovery"),
                .defaultsFile = QStringLiteral("defaults"),
            },
            [&wrongTargetWrites](
                const QString &,
                const Components::ComponentConfiguration &,
                QString &
            ) {
                ++wrongTargetWrites;
                return true;
            }
        );
        const auto wrongTarget = wrongTargetStore.migrate(
            previousWorkspaceConfiguration(), wrongTargetCatalog
        );
        QVERIFY(!wrongTarget.changed);
        QVERIFY(wrongTarget.writable);
        QCOMPARE(wrongTargetWrites, 0);
    }

    void importsLegacyWorkspaceSettingsOnlyOnTrueFirstRun()
    {
        QTemporaryDir baselineDirectory;
        QTemporaryDir migratedDirectory;
        QVERIFY(baselineDirectory.isValid());
        QVERIFY(migratedDirectory.isValid());

        const auto baselinePaths = Tests::componentPathsFor(
            baselineDirectory.path(), defaultsFile()
        );
        const auto baseline = ComponentStore(baselinePaths).load(catalog());
        QVERIFY2(baseline.available, qPrintable(baseline.error));

        const auto migratedPaths = Tests::componentPathsFor(
            migratedDirectory.path(), defaultsFile()
        );
        const LegacyWorkspaceSettings legacy{
            .labelMode = QStringLiteral("names"),
            .showApplications = true,
            .maximumApplications = 5,
            .occupiedOnly = true,
            .scrollMode = QStringLiteral("reversed"),
        };
        const auto migrated = ComponentStore(migratedPaths).load(
            catalog(),
            legacy
        );
        QVERIFY2(migrated.available, qPrintable(migrated.error));
        QVERIFY(migrated.writable);
        QCOMPARE(migrated.loadState, ComponentLoadState::Normal);

        auto expected = baseline.state;
        const auto instanceId = QString::fromLatin1(
            Components::workspaceSwitcherDefaultInstanceId
        );
        expected.instances[instanceId].settings = {
            {QStringLiteral("showIdentifiers"), true},
            {QStringLiteral("showNames"), true},
            {QStringLiteral("showApplications"), true},
            {QStringLiteral("maximumApplications"), 5},
            {QStringLiteral("occupiedOnly"), true},
            {QStringLiteral("scrollMode"), QStringLiteral("reversed")},
        };
        QCOMPARE(migrated.state, expected);
        QCOMPARE(migrated.state.revision, quint64(0));
        QCOMPARE(
            Tests::readBytes(migratedPaths.activeFile),
            Tests::readBytes(migratedPaths.recoveryFile)
        );

        const LegacyWorkspaceSettings different{
            .labelMode = QStringLiteral("compact"),
            .showApplications = false,
            .maximumApplications = 1,
            .occupiedOnly = false,
            .scrollMode = QStringLiteral("normal"),
        };
        const auto reloaded = ComponentStore(migratedPaths).load(
            catalog(),
            different
        );
        QVERIFY2(reloaded.available, qPrintable(reloaded.error));
        QCOMPARE(reloaded.state, migrated.state);
        QCOMPARE(reloaded.loadState, ComponentLoadState::Normal);
    }

    void mapsEveryLegacyLabelModeOnFirstRun_data()
    {
        QTest::addColumn<QString>("labelMode");
        QTest::addColumn<bool>("showIdentifiers");
        QTest::addColumn<bool>("showNames");
        QTest::newRow("numbers")
            << QStringLiteral("numbers") << true << false;
        QTest::newRow("compact")
            << QStringLiteral("compact") << false << false;
        QTest::newRow("names")
            << QStringLiteral("names") << true << true;
    }

    void mapsEveryLegacyLabelModeOnFirstRun()
    {
        QFETCH(QString, labelMode);
        QFETCH(bool, showIdentifiers);
        QFETCH(bool, showNames);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        const LegacyWorkspaceSettings legacy{
            .labelMode = labelMode,
            .showApplications = true,
            .maximumApplications = 4,
            .occupiedOnly = true,
            .scrollMode = QStringLiteral("normal"),
        };
        const auto loaded = ComponentStore(paths).load(catalog(), legacy);
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        const auto settings = loaded.state.instances.value(workspaceInstanceId).settings;
        QCOMPARE(
            settings.value(QStringLiteral("showIdentifiers")).toBool(),
            showIdentifiers
        );
        QCOMPARE(
            settings.value(QStringLiteral("showNames")).toBool(),
            showNames
        );
        QVERIFY(!settings.contains(QStringLiteral("labelMode")));
        QCOMPARE(
            settings.value(QStringLiteral("showApplications")).toBool(),
            true
        );
        QCOMPARE(
            settings.value(QStringLiteral("maximumApplications")).toInt(),
            4
        );
        QCOMPARE(
            settings.value(QStringLiteral("occupiedOnly")).toBool(),
            true
        );
        QCOMPARE(
            settings.value(QStringLiteral("scrollMode")).toString(),
            QStringLiteral("normal")
        );
    }

    void existingOrDamagedComponentFilesNeverImportLegacy()
    {
        const LegacyWorkspaceSettings legacy{
            .labelMode = QStringLiteral("names"),
            .showApplications = true,
            .maximumApplications = 5,
            .occupiedOnly = true,
            .scrollMode = QStringLiteral("reversed"),
        };

        for (const auto &scenario : {
                 QStringLiteral("active"),
                 QStringLiteral("recovery"),
                 QStringLiteral("damaged"),
             }) {
            QTemporaryDir directory;
            QVERIFY(directory.isValid());
            const auto paths = Tests::componentPathsFor(
                directory.path(), defaultsFile()
            );
            const auto initial = ComponentStore(paths).load(catalog());
            QVERIFY2(initial.available, qPrintable(initial.error));

            if (scenario == QStringLiteral("active")) {
                QVERIFY(QFile::remove(paths.recoveryFile));
            } else if (scenario == QStringLiteral("recovery")) {
                QVERIFY(QFile::remove(paths.activeFile));
            } else {
                QVERIFY(Tests::writeBytes(
                    paths.activeFile, QByteArrayLiteral("broken\n")
                ));
                QVERIFY(Tests::writeBytes(
                    paths.recoveryFile, QByteArrayLiteral("broken too\n")
                ));
            }

            const auto loaded = ComponentStore(paths).load(catalog(), legacy);
            QVERIFY2(loaded.available, qPrintable(loaded.error));
            QCOMPARE(
                loaded.state.instances.value(workspaceInstanceId).settings,
                Components::workspaceSwitcherDefaultSettings()
            );
            QCOMPARE(
                loaded.loadState,
                scenario == QStringLiteral("damaged")
                    ? ComponentLoadState::Defaulted
                    : scenario == QStringLiteral("recovery")
                        ? ComponentLoadState::Recovered
                        : ComponentLoadState::Normal
            );
        }
    }

    void ignoresInvalidTypedLegacyWorkspaceSettings()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto paths = Tests::componentPathsFor(
            directory.path(), defaultsFile()
        );
        const LegacyWorkspaceSettings invalid{
            .labelMode = QStringLiteral("icons"),
            .showApplications = true,
            .maximumApplications = 99,
            .occupiedOnly = true,
            .scrollMode = QStringLiteral("natural"),
        };

        const auto loaded = ComponentStore(paths).load(catalog(), invalid);
        QVERIFY2(loaded.available, qPrintable(loaded.error));
        QCOMPARE(
            loaded.state.instances.value(workspaceInstanceId).settings,
            Components::workspaceSwitcherDefaultSettings()
        );
    }

    void persistFailurePhases_data()
    {
        QTest::addColumn<int>("failedWrite");
        QTest::addColumn<bool>("expectedSuccess");
        QTest::addColumn<int>("expectedCalls");
        QTest::newRow("recovery-current") << 1 << false << 1;
        QTest::newRow("active-next") << 2 << false << 2;
        QTest::newRow("recovery-refresh-best-effort") << 3 << true << 3;
    }

    void persistFailurePhases()
    {
        QFETCH(int, failedWrite);
        QFETCH(bool, expectedSuccess);
        QFETCH(int, expectedCalls);
        int calls = 0;
        QVector<quint64> revisions;
        ComponentStore store(
            {
                .activeFile = QStringLiteral("active"),
                .recoveryFile = QStringLiteral("recovery"),
                .defaultsFile = QStringLiteral("defaults"),
            },
            [&calls, &revisions, failedWrite](
                const QString &,
                const Components::ComponentConfiguration &state,
                QString &error
            ) {
                ++calls;
                revisions.append(state.revision);
                if (calls == failedWrite) {
                    error = QStringLiteral("injected write failure");
                    return false;
                }
                return true;
            }
        );
        Components::ComponentConfiguration current;
        current.revision = 4;
        auto next = current;
        next.revision = 5;
        QString error;
        QCOMPARE(store.persist(current, next, error), expectedSuccess);
        QCOMPARE(calls, expectedCalls);
        if (failedWrite == 1) {
            QCOMPARE(revisions, QVector<quint64>{4});
        } else if (failedWrite == 2) {
            QCOMPARE(revisions, QVector<quint64>({4, 5}));
        } else {
            QCOMPARE(revisions, QVector<quint64>({4, 5, 5}));
        }
    }
};

QTEST_GUILESS_MAIN(ComponentStoreTest)
#include "component_store_test.moc"
