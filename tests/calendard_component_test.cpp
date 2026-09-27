#include "component_config_test_fixture.h"
#include "componentd/system_catalog.h"
#include "searchd/gio_application_adapter.h"

#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

#include <limits>

using namespace HyprShelld;

namespace {

const QString calendardId = QString::fromLatin1(Components::calendardComponentId);
const QString desktopId = QString::fromLatin1(Searchd::calendardDesktopId);

QString defaultsFile()
{
    return QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE);
}

QString componentDirectory()
{
    return QDir(QFileInfo(QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE)).absolutePath())
        .filePath(QStringLiteral("../io.github.coastlinesec.hyprshelld.calendard"));
}

Components::ConfigurationCatalog catalog()
{
    return Tests::configurationCatalog(defaultsFile(),
        QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE));
}

Components::ComponentConfiguration defaultState()
{
    const auto result = Components::parseComponentConfiguration(
        Tests::readBytes(defaultsFile()), catalog());
    Q_ASSERT(result);
    return *result.value;
}

Components::ComponentManifest manifest()
{
    const auto result = Components::parseComponentManifest(
        Tests::readBytes(componentDirectory() + QStringLiteral("/manifest.json")),
        Components::ComponentOrigin::System);
    Q_ASSERT(result);
    return *result.value;
}

class CatalogLoader final : public Searchd::GioApplicationCatalogLoader {
public:
    bool unavailable = false;
    std::expected<QVector<Searchd::GioApplicationEntry>,
                  Searchd::GioApplicationCatalogLoadError> load() override
    {
        if (unavailable)
            return std::unexpected(Searchd::GioApplicationCatalogLoadError::SourceUnavailable);
        return QVector<Searchd::GioApplicationEntry>{
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = desktopId, .name = QStringLiteral("Calendard"),
            })),
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = QStringLiteral("org.example.Other.desktop"),
                .name = QStringLiteral("Other calendar"),
            })),
        };
    }
};

class LaunchExecutor final : public Searchd::GioApplicationLaunchExecutor {
public:
    int calls = 0;
    Searchd::ApplicationActivationResult launch(
        const Searchd::GioApplicationEntry &,
        const Searchd::ApplicationActivationRequest &) override
    {
        ++calls;
        return Searchd::ApplicationActivationResult(Searchd::ApplicationActivationStatus::Accepted);
    }
};

} // namespace

class CalendardComponentTest final : public QObject {
    Q_OBJECT

private slots:
    void exactProtectedApplicationIsSupported()
    {
        const auto value = manifest();
        QVERIFY(value.type == Components::ComponentType::ShellApplication);
        QVERIFY(value.runtime.kind == Components::RuntimeKind::ProcessV1);
        QVERIFY(Components::validateCurrentHostSupport(value).isEmpty());
        const auto parsedUser = Components::parseComponentManifest(
            Tests::readBytes(componentDirectory() + QStringLiteral("/manifest.json")),
            Components::ComponentOrigin::User);
        QVERIFY(!parsedUser);
    }

    void processSupportDoesNotAuthorizeOtherEntrypoints_data()
    {
        QTest::addColumn<int>("mutation");
        for (int value = 0; value < 7; ++value)
            QTest::newRow(qPrintable(QString::number(value))) << value;
    }

    void processSupportDoesNotAuthorizeOtherEntrypoints()
    {
        QFETCH(int, mutation);
        auto value = manifest();
        switch (mutation) {
        case 0: value.origin = Components::ComponentOrigin::User; break;
        case 1: value.id = QStringLiteral("org.example.calendar"); break;
        case 2: value.runtime.entrypoint = QStringLiteral("other-program"); break;
        case 3: value.runtime.arguments = {QStringLiteral("--arbitrary")}; break;
        case 4: value.type = Components::ComponentType::ShellService; break;
        case 5: value.requestedCapabilities.append({
            .id = QStringLiteral("shell.files.read"), .reason = QStringLiteral("Read files")}); break;
        case 6: value.dependencies.append({
            .id = QStringLiteral("org.example.service"), .versionRequirement = QStringLiteral("1.0.0")}); break;
        }
        QVERIFY(!Components::validateCurrentHostSupport(value).isEmpty());
    }

    void packageDigestMatchesProtectedDefaults()
    {
        const auto loaded = Components::SystemCatalog::load(
            QFileInfo(componentDirectory()).absolutePath());
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        const auto *entry = loaded.catalog->find(calendardId);
        QVERIFY(entry);
        QCOMPARE(entry->packageDigest, defaultState().components.value(calendardId).packageDigest);
        QCOMPARE(entry->manifest, manifest());
    }

    void preferencesAreCompleteAndStrict()
    {
        const auto entry = catalog().entries.value(calendardId);
        QCOMPARE(Components::normalizeSettings(entry.settingsSchema,
                     Components::SettingScope::Component, {}, true).value,
                 std::optional(Components::calendardDefaultSettings()));
        for (const auto &week : {QStringLiteral("follow-region"), QStringLiteral("monday"),
                                 QStringLiteral("sunday")}) {
            for (int duration = 30; duration <= 120; duration += 30) {
                for (const auto &view : {QStringLiteral("month"), QStringLiteral("week"),
                                         QStringLiteral("day"), QStringLiteral("agenda")}) {
                    const QJsonObject settings{{QStringLiteral("defaultView"), view},
                        {QStringLiteral("weekStart"), week}, {QStringLiteral("defaultDurationMinutes"), duration}};
                    QVERIFY(Components::isValidCalendardSettings(settings));
                    const auto normalized = Components::normalizeSettings(entry.settingsSchema,
                        Components::SettingScope::Component, settings, true);
                    QVERIFY(normalized);
                    QCOMPARE(*normalized.value, settings);
                }
            }
        }
        for (const auto &invalid : QVector<QJsonObject>{
                 {{QStringLiteral("weekStart"), QStringLiteral("invalid")}},
                 {{QStringLiteral("defaultView"), QStringLiteral("year")}},
                 {{QStringLiteral("defaultDurationMinutes"), 31}},
                 {{QStringLiteral("defaultDurationMinutes"), 30.5}},
                 {{QStringLiteral("defaultDurationMinutes"), QStringLiteral("60")}},
                 {{QStringLiteral("defaultDurationMinutes"), 0}},
                 {{QStringLiteral("defaultDurationMinutes"), 150}},
                 {{QStringLiteral("accessToken"), QStringLiteral("secret")}},
             }) {
            QVERIFY(!Components::normalizeSettings(entry.settingsSchema,
                Components::SettingScope::Component, invalid, true));
            QVERIFY(!Components::isValidCalendardSettings(invalid));
        }
    }

    void existingCustomStoreIntroducesOnlyApplicationAvailability()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        auto previous = defaultState();
        previous.components.remove(calendardId);
        previous.revision = 37;
        previous.instances.clear();
        previous.bars.clear();
        previous.components[QString::fromLatin1(Components::timeComponentId)].enabled = false;
        const auto paths = Tests::componentPathsFor(root.path(), defaultsFile());
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        auto expected = previous;
        expected.components.insert(calendardId, defaultState().components.value(calendardId));
        ++expected.revision;
        const auto result = ComponentStore(paths).load(catalog());
        QVERIFY2(result.available && result.writable, qPrintable(result.error));
        QCOMPARE(result.state, expected);
        QCOMPARE(ComponentStore(paths).load(catalog()).state, expected);
        QCOMPARE(Tests::readBytes(paths.activeFile), Tests::readBytes(paths.recoveryFile));
    }

    void disableReenableAndPreferencesSurviveRestart()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto paths = Tests::componentPathsFor(root.path(), defaultsFile());
        ComponentStore store(paths);
        const auto first = store.load(catalog());
        QVERIFY2(first.available && first.writable, qPrintable(first.error));
        auto disabled = first.state;
        auto &desired = disabled.components[calendardId];
        desired.enabled = false;
        desired.settings = {{QStringLiteral("defaultView"), QStringLiteral("week")}, {QStringLiteral("weekStart"), QStringLiteral("sunday")},
                            {QStringLiteral("defaultDurationMinutes"), 90}};
        ++disabled.revision;
        QString error;
        QVERIFY2(store.persist(first.state, disabled, error), qPrintable(error));
        QCOMPARE(ComponentStore(paths).load(catalog()).state, disabled);
        auto enabled = disabled;
        enabled.components[calendardId].enabled = true;
        ++enabled.revision;
        QVERIFY2(store.persist(disabled, enabled, error), qPrintable(error));
        QCOMPARE(ComponentStore(paths).load(catalog()).state, enabled);
        QCOMPARE(enabled.instances, first.state.instances);
        QCOMPARE(enabled.bars, first.state.bars);
    }

    void viewPreferenceUpgradeRetainsExistingChoices()
    {
        auto previous = defaultState();
        previous.revision = 29;
        auto &desired = previous.components[calendardId];
        desired.packageDigest = QStringLiteral("37a1e016796a77731789bf3fd89f6c69a59cb614c7a6ab6d95995e4207debd1f");
        desired.enabled = false;
        desired.settings = {{QStringLiteral("weekStart"), QStringLiteral("sunday")},
                            {QStringLiteral("defaultDurationMinutes"), 90}};
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto paths = Tests::componentPathsFor(root.path(), defaultsFile());
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        auto expected = previous;
        expected.components[calendardId].packageDigest = defaultState().components.value(calendardId).packageDigest;
        expected.components[calendardId].settings.insert(QStringLiteral("defaultView"), QStringLiteral("month"));
        ++expected.revision;
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available && loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QCOMPARE(ComponentStore(paths).load(catalog()).state, expected);
        QCOMPARE(Tests::readBytes(paths.activeFile), Tests::readBytes(paths.recoveryFile));
    }

    void incompleteOrExhaustedAuthorityDoesNotIntroduceApplication_data()
    {
        QTest::addColumn<int>("mutation");
        for (int value = 0; value < 5; ++value)
            QTest::newRow(qPrintable(QString::number(value))) << value;
    }

    void incompleteOrExhaustedAuthorityDoesNotIntroduceApplication()
    {
        QFETCH(int, mutation);
        auto previous = defaultState();
        previous.components.remove(calendardId);
        auto currentCatalog = catalog();
        switch (mutation) {
        case 0: currentCatalog.entries.remove(calendardId); break;
        case 1: currentCatalog.entries[calendardId].origin = Components::ComponentOrigin::User; break;
        case 2: currentCatalog.entries[calendardId].packageDigest = QString(64, QLatin1Char('0')); break;
        case 3: currentCatalog.entries[calendardId].activationSupported = false; break;
        case 4: previous.revision = std::numeric_limits<quint64>::max(); break;
        }
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto paths = Tests::componentPathsFor(root.path(), defaultsFile());
        const auto result = ComponentStore(paths).migrate(previous, currentCatalog);
        QVERIFY(!result.changed);
        QCOMPARE(result.state, previous);
        QVERIFY(!QFileInfo::exists(paths.activeFile));
        QVERIFY(!QFileInfo::exists(paths.recoveryFile));
    }

    void failedIntroductionDoesNotPublishAvailability()
    {
        auto previous = defaultState();
        previous.components.remove(calendardId);
        QTemporaryDir root;
        QVERIFY(root.isValid());
        ComponentStore store(Tests::componentPathsFor(root.path(), defaultsFile()),
            [](const QString &, const Components::ComponentConfiguration &, QString &error) {
                error = QStringLiteral("Synthetic write failure");
                return false;
            });
        const auto result = store.migrate(previous, catalog());
        QVERIFY(!result.changed);
        QVERIFY(!result.writable);
        QCOMPARE(result.state, previous);
        QVERIFY(!result.error.isEmpty());
    }

    void searchProjectionAndActivationFailClosed()
    {
        CatalogLoader loader;
        Searchd::GioApplicationCatalog source(loader);
        LaunchExecutor executor;
        bool authoritativeEnabled = false;
        int authorityChecks = 0;
        Searchd::GioApplicationActivationBackend backend(source, executor, [&] {
            ++authorityChecks;
            return authoritativeEnabled;
        });
        Searchd::LauncherCore launcher(source, backend);
        QCOMPARE(source.refresh(), Searchd::GioApplicationCatalogRefreshStatus::Published);
        QVERIFY(!source.snapshot()->application(desktopId));
        QCOMPARE(source.snapshot()->applications().size(), 1);
        const auto generation = source.snapshot()->generation();
        const Searchd::ApplicationActivationRequest request(generation, desktopId);
        QCOMPARE(backend.activate(request).status(), Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(executor.calls, 0);
        source.setCalendardEnabled(true);
        QVERIFY(source.snapshot()->application(desktopId));
        QCOMPARE(launcher.query(QStringLiteral("Calendard"))->applications().size(), 1);
        QCOMPARE(backend.activate(request).status(), Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(authorityChecks, 1);
        authoritativeEnabled = true;
        QCOMPARE(backend.activate(request).status(), Searchd::ApplicationActivationStatus::Accepted);
        QCOMPARE(executor.calls, 1);
        // The fresh authority check wins even before the asynchronous projection catches up.
        authoritativeEnabled = false;
        QCOMPARE(backend.activate(request).status(), Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(executor.calls, 1);
        source.setCalendardEnabled(false);
        loader.unavailable = true;
        QCOMPARE(source.refresh(), Searchd::GioApplicationCatalogRefreshStatus::SourceUnavailable);
        QVERIFY(!source.snapshot()->application(desktopId));
        QVERIFY(launcher.query(QStringLiteral("Calendard"))->applications().isEmpty());
        QCOMPARE(backend.activate(request).status(), Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(executor.calls, 1);
        QCOMPARE(launcher.activate(Searchd::ApplicationActivationRequest(generation,
            QStringLiteral("org.example.Other.desktop"))).status(),
            Searchd::ApplicationActivationStatus::Accepted);
        QCOMPARE(executor.calls, 2);
    }

    void enabledProjectionWithoutAuthorizerCannotLaunchCalendard()
    {
        CatalogLoader loader;
        Searchd::GioApplicationCatalog source(loader);
        source.setCalendardEnabled(true);
        QCOMPARE(source.refresh(), Searchd::GioApplicationCatalogRefreshStatus::Published);
        LaunchExecutor executor;
        Searchd::GioApplicationActivationBackend backend(source, executor);
        QCOMPARE(backend.activate(Searchd::ApplicationActivationRequest(
            source.snapshot()->generation(), desktopId)).status(),
            Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(executor.calls, 0);
    }
};

QTEST_GUILESS_MAIN(CalendardComponentTest)

#include "calendard_component_test.moc"
