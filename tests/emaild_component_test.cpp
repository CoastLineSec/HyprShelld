#include "application/first_party_application_gate.h"
#include "component_config_test_fixture.h"
#include "componentd/system_catalog.h"
#include "searchd/gio_application_adapter.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;

namespace {

const QString emailComponentId =
    QString::fromLatin1(Components::emaildComponentId);
const QString contactsComponentId =
    QString::fromLatin1(Components::contactsdComponentId);
const QString contactsDesktopId =
    QString::fromLatin1(Searchd::contactsdDesktopId);
const QString filesComponentId =
    QString::fromLatin1(Components::filesComponentId);
const QString filesDesktopId =
    QString::fromLatin1(Searchd::filesDesktopId);
const QString weatherdComponentId = QString::fromLatin1(Components::weatherdComponentId);
const QString clockdComponentId = QString::fromLatin1(Components::clockdComponentId);
const QString calculatordComponentId = QString::fromLatin1(Components::calculatordComponentId);
const QString notepaddComponentId =
    QString::fromLatin1(Components::notepaddComponentId);
const QString notepaddDesktopId =
    QString::fromLatin1(Searchd::notepaddDesktopId);
const QString calendarDesktopId =
    QString::fromLatin1(Searchd::calendardDesktopId);
const QString emailDesktopId =
    QString::fromLatin1(Searchd::emaildDesktopId);

QString defaultsFile()
{
    return QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE);
}

QString componentDirectory()
{
    return QDir(QFileInfo(QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE))
                    .absolutePath())
        .filePath(QStringLiteral(
            "../io.github.coastlinesec.hyprshelld.emaild"));
}

Components::ConfigurationCatalog catalog()
{
    return Tests::configurationCatalog(
        defaultsFile(),
        QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE)
    );
}

Components::ComponentConfiguration defaultState()
{
    const auto parsed = Components::parseComponentConfiguration(
        Tests::readBytes(defaultsFile()),
        catalog()
    );
    Q_ASSERT(parsed);
    return *parsed.value;
}

Components::ComponentManifest manifest()
{
    const auto parsed = Components::parseComponentManifest(
        Tests::readBytes(
            componentDirectory() + QStringLiteral("/manifest.json")
        ),
        Components::ComponentOrigin::System
    );
    Q_ASSERT(parsed);
    return *parsed.value;
}

QByteArray emaildSchemaBytes()
{
    return Tests::readBytes(
        componentDirectory() + QStringLiteral("/settings.schema.json")
    );
}

QVariantList emaildComponentFields()
{
    return {
        quint32(1), QStringLiteral("shell-application"), QStringLiteral("0.1.0"),
        QStringLiteral("Emaild"), QStringLiteral("Email"),
        QStringList{QStringLiteral("CoastLineSec")}, QStringList{QString()},
        QStringList{QStringLiteral("https://github.com/CoastLineSec/HyprShelld")},
        QStringLiteral("LicenseRef-HyprShelld"),
        QStringLiteral("https://github.com/CoastLineSec/HyprShelld"),
        QStringLiteral("https://github.com/CoastLineSec/HyprShelld"),
        QStringLiteral("https://github.com/CoastLineSec/HyprShelld/issues"),
        QStringLiteral("1.0"), QStringLiteral("process-v1"), QString(),
        QStringLiteral("hyprshelld-email"),
        QStringList{QStringLiteral("--run-service")}, emaildSchemaBytes(),
        QStringList(), QStringList(), QStringList(), QStringList(),
        catalog().entries.value(emailComponentId).packageDigest,
        QStringLiteral("system"), false,
    };
}

QDBusMessage reply(const QVariantList &arguments)
{
    return QDBusMessage::createMethodCall(
        QStringLiteral("org.hyprshelld.Config1"),
        QStringLiteral("/org/hyprshelld/Config1/Components"),
        QStringLiteral("org.hyprshelld.ComponentConfig1"),
        QStringLiteral("GetSnapshot")
    ).createReply(arguments);
}

class CatalogLoader final : public Searchd::GioApplicationCatalogLoader {
public:
    std::expected<QVector<Searchd::GioApplicationEntry>,
                  Searchd::GioApplicationCatalogLoadError>
    load() override
    {
        return QVector<Searchd::GioApplicationEntry>{
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = contactsDesktopId,
                .name = QStringLiteral("Contactsd"),
            })),
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = filesDesktopId,
                .name = QStringLiteral("Files"),
            })),
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = QString::fromLatin1(Searchd::weatherdDesktopId),
                .name = QStringLiteral("Weather"),
            })),
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = QString::fromLatin1(Searchd::clockdDesktopId),
                .name = QStringLiteral("Clock"),
            })),
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = QString::fromLatin1(Searchd::calculatordDesktopId),
                .name = QStringLiteral("Calculator"),
            })),
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = notepaddDesktopId,
                .name = QStringLiteral("Notepadd"),
            })),
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = calendarDesktopId,
                .name = QStringLiteral("Calendard"),
            })),
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = emailDesktopId,
                .name = QStringLiteral("Emaild"),
            })),
            Searchd::GioApplicationEntry(Searchd::ApplicationRecord({
                .desktopId = QStringLiteral("org.example.Other.desktop"),
                .name = QStringLiteral("Other"),
            })),
        };
    }
};

class LaunchExecutor final : public Searchd::GioApplicationLaunchExecutor {
public:
    int calls = 0;

    Searchd::ApplicationActivationResult launch(
        const Searchd::GioApplicationEntry &,
        const Searchd::ApplicationActivationRequest &
    ) override
    {
        ++calls;
        return Searchd::ApplicationActivationResult(
            Searchd::ApplicationActivationStatus::Accepted
        );
    }
};

} // namespace

class EmaildComponentTest final : public QObject {
    Q_OBJECT

private slots:
    void protectedCatalogIsClosedAndExact()
    {
        QCOMPARE(firstPartyApplications().size(), std::size_t{8});
        const auto &descriptor = firstPartyApplicationDescriptor(
            FirstPartyApplication::Emaild
        );
        QCOMPARE(descriptor.componentId, Components::emaildComponentId);
        QCOMPARE(descriptor.entrypoint, Components::emaildComponentEntrypoint);
        QCOMPARE(descriptor.systemdUnit, "hyprshelld-email.service");
        QCOMPARE(descriptor.bus, "org.hyprshelld.EmailApp1");
        QCOMPARE(descriptor.path, "/org/hyprshelld/EmailApp1");
        QCOMPARE(descriptor.desktopId,
                 "io.github.CoastLineSec.HyprShelld.Email.desktop");

        const auto endpoints = firstPartyApplicationDisableEndpoints(
            FirstPartyApplication::Emaild
        );
        QCOMPARE(endpoints.size(), std::size_t{2});
        QVERIFY(endpoints[0].disableProtocol
                == FirstPartyDisableProtocol::ApplicationBooleanV1);
        QCOMPARE(endpoints[1].bus, "org.hyprshelld.Email1");
        QCOMPARE(endpoints[1].path, "/org/hyprshelld/Email1");
        QVERIFY(endpoints[1].disableProtocol
                == FirstPartyDisableProtocol::EmailEngineRetainedWorkV1);
    }

    void contactsHasSeparateProtectedWindowAndEngine()
    {
        constexpr auto app = FirstPartyApplication::Contactsd;
        const auto &descriptor = firstPartyApplicationDescriptor(app);
        QCOMPARE(descriptor.componentId, Components::contactsdComponentId);
        QCOMPARE(descriptor.entrypoint, Components::contactsdComponentEntrypoint);
        QCOMPARE(descriptor.systemdUnit, "hyprshelld-contacts.service");
        QCOMPARE(descriptor.desktopId, Searchd::contactsdDesktopId);

        const auto endpoints = firstPartyApplicationDisableEndpoints(app);
        QCOMPARE(endpoints.size(), std::size_t{2});
        QCOMPARE(endpoints[0].bus, "org.hyprshelld.ContactsApp1");
        QCOMPARE(endpoints[1].bus, "org.hyprshelld.Contacts1");
        for (const auto &endpoint : endpoints) {
            QCOMPARE(endpoint.disableProtocol, FirstPartyDisableProtocol::ApplicationBooleanV1);
        }

        const auto loaded = Components::SystemCatalog::load(
            QFileInfo(componentDirectory()).absolutePath());
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        const auto *entry = loaded.catalog->find(contactsComponentId);
        QVERIFY(entry);
        QCOMPARE(entry->packageDigest,
                 defaultState().components.value(contactsComponentId).packageDigest);
        auto nearby = manifest();
        nearby.id = contactsComponentId;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.runtime.entrypoint = QString::fromLatin1(Components::contactsdComponentEntrypoint);
        QVERIFY(Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::User;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
    }

    void filesHasAProtectedWindowAndTransferWorker()
    {
        constexpr auto app = FirstPartyApplication::Files;
        const auto &descriptor = firstPartyApplicationDescriptor(app);
        QCOMPARE(descriptor.componentId, Components::filesComponentId);
        QCOMPARE(descriptor.entrypoint, Components::filesComponentEntrypoint);
        QCOMPARE(descriptor.systemdUnit, "hyprshelld-files.service");
        QCOMPARE(descriptor.desktopId, Searchd::filesDesktopId);
        const auto endpoints = firstPartyApplicationDisableEndpoints(app);
        QCOMPARE(endpoints.size(), std::size_t{2});
        QCOMPARE(endpoints[1].bus, "org.hyprshelld.Files1");
        QCOMPARE(endpoints[1].path, "/org/hyprshelld/Files1");
        QCOMPARE(endpoints[1].disableProtocol, FirstPartyDisableProtocol::ApplicationBooleanV1);
        QCOMPARE(endpoints[0].bus, "org.hyprshelld.FilesApp1");
        QCOMPARE(endpoints[0].path, "/org/hyprshelld/FilesApp1");
        QCOMPARE(endpoints[0].disableProtocol, FirstPartyDisableProtocol::ApplicationBooleanV1);

        const auto loaded = Components::SystemCatalog::load(
            QFileInfo(componentDirectory()).absolutePath());
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        const auto *entry = loaded.catalog->find(filesComponentId);
        QVERIFY(entry);
        QCOMPARE(entry->packageDigest, defaultState().components.value(filesComponentId).packageDigest);
        auto nearby = entry->manifest;
        QVERIFY(Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::User;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::System;
        nearby.id = contactsComponentId;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
    }

    void notepaddHasOnlyItsProtectedApplicationEndpoint()
    {
        constexpr auto app = FirstPartyApplication::Notepadd;
        const auto &descriptor = firstPartyApplicationDescriptor(app);
        QCOMPARE(descriptor.componentId, Components::notepaddComponentId);
        QCOMPARE(descriptor.entrypoint, Components::notepaddComponentEntrypoint);
        QCOMPARE(descriptor.systemdUnit, "hyprshelld-notepadd.service");
        QCOMPARE(descriptor.desktopId, Searchd::notepaddDesktopId);
        const auto endpoints = firstPartyApplicationDisableEndpoints(app);
        QCOMPARE(endpoints.size(), std::size_t{1});
        QCOMPARE(endpoints[0].bus, "org.hyprshelld.Notepadd1");
        QCOMPARE(endpoints[0].path, "/org/hyprshelld/Notepadd1");
        QCOMPARE(endpoints[0].disableProtocol, FirstPartyDisableProtocol::ApplicationBooleanV1);

        const auto loaded = Components::SystemCatalog::load(
            QFileInfo(componentDirectory()).absolutePath());
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        const auto *entry = loaded.catalog->find(notepaddComponentId);
        QVERIFY(entry);
        QCOMPARE(entry->packageDigest, defaultState().components.value(notepaddComponentId).packageDigest);
        auto nearby = entry->manifest;
        QVERIFY(Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::User;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::System;
        nearby.id = contactsComponentId;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
    }

    void weatherdHasOnlyItsProtectedApplicationEndpoint()
    {
        constexpr auto app = FirstPartyApplication::Weather;
        const auto &descriptor = firstPartyApplicationDescriptor(app);
        QCOMPARE(descriptor.componentId, Components::weatherdComponentId);
        QCOMPARE(descriptor.entrypoint, Components::weatherdComponentEntrypoint);
        QCOMPARE(descriptor.systemdUnit, "hyprshelld-weather.service");
        QCOMPARE(descriptor.desktopId, Searchd::weatherdDesktopId);
        const auto endpoints = firstPartyApplicationDisableEndpoints(app);
        QCOMPARE(endpoints.size(), std::size_t{1});
        QCOMPARE(endpoints[0].bus, "org.hyprshelld.WeatherApp1");
        QCOMPARE(endpoints[0].path, "/org/hyprshelld/WeatherApp1");
        QCOMPARE(endpoints[0].disableProtocol, FirstPartyDisableProtocol::ApplicationBooleanV1);

        const auto loaded = Components::SystemCatalog::load(
            QFileInfo(componentDirectory()).absolutePath());
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        const auto *entry = loaded.catalog->find(weatherdComponentId);
        QVERIFY(entry);
        QCOMPARE(entry->packageDigest, defaultState().components.value(weatherdComponentId).packageDigest);
        auto nearby = entry->manifest;
        QVERIFY(Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::User;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::System;
        nearby.id = contactsComponentId;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
    }

    void clockdHasOnlyItsProtectedApplicationEndpoint()
    {
        constexpr auto app = FirstPartyApplication::Clock;
        const auto &descriptor = firstPartyApplicationDescriptor(app);
        QCOMPARE(descriptor.componentId, Components::clockdComponentId);
        QCOMPARE(descriptor.entrypoint, Components::clockdComponentEntrypoint);
        QCOMPARE(descriptor.systemdUnit, "hyprshelld-clock.service");
        QCOMPARE(descriptor.desktopId, Searchd::clockdDesktopId);
        const auto endpoints = firstPartyApplicationDisableEndpoints(app);
        QCOMPARE(endpoints.size(), std::size_t{1});
        QCOMPARE(endpoints[0].bus, "org.hyprshelld.ClockApp1");
        QCOMPARE(endpoints[0].path, "/org/hyprshelld/ClockApp1");
        QCOMPARE(endpoints[0].disableProtocol, FirstPartyDisableProtocol::ApplicationBooleanV1);

        const auto loaded = Components::SystemCatalog::load(
            QFileInfo(componentDirectory()).absolutePath());
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        const auto *entry = loaded.catalog->find(clockdComponentId);
        QVERIFY(entry);
        QCOMPARE(entry->packageDigest, defaultState().components.value(clockdComponentId).packageDigest);
        auto nearby = entry->manifest;
        QVERIFY(Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::User;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::System;
        nearby.id = contactsComponentId;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
    }

    void calculatordHasOnlyItsProtectedApplicationEndpoint()
    {
        constexpr auto app = FirstPartyApplication::Calculatord;
        const auto &descriptor = firstPartyApplicationDescriptor(app);
        QCOMPARE(descriptor.componentId, Components::calculatordComponentId);
        QCOMPARE(descriptor.entrypoint, Components::calculatordComponentEntrypoint);
        QCOMPARE(descriptor.systemdUnit, "hyprshelld-calculatord.service");
        QCOMPARE(descriptor.desktopId, Searchd::calculatordDesktopId);
        const auto endpoints = firstPartyApplicationDisableEndpoints(app);
        QCOMPARE(endpoints.size(), std::size_t{1});
        QCOMPARE(endpoints[0].bus, "org.hyprshelld.CalculatorApp1");
        QCOMPARE(endpoints[0].path, "/org/hyprshelld/CalculatorApp1");
        QCOMPARE(endpoints[0].disableProtocol, FirstPartyDisableProtocol::ApplicationBooleanV1);

        const auto loaded = Components::SystemCatalog::load(
            QFileInfo(componentDirectory()).absolutePath());
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        const auto *entry = loaded.catalog->find(calculatordComponentId);
        QVERIFY(entry);
        QCOMPARE(entry->packageDigest, defaultState().components.value(calculatordComponentId).packageDigest);
        auto nearby = entry->manifest;
        QVERIFY(Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::User;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
        nearby.origin = Components::ComponentOrigin::System;
        nearby.id = contactsComponentId;
        QVERIFY(!Components::validateCurrentHostSupport(nearby).isEmpty());
    }

    void exactProtectedManifestAndDigestAreSupported()
    {
        const auto value = manifest();
        QCOMPARE(value.id, emailComponentId);
        QVERIFY(value.type == Components::ComponentType::ShellApplication);
        QVERIFY(value.runtime.kind == Components::RuntimeKind::ProcessV1);
        QCOMPARE(value.runtime.entrypoint,
                 QString::fromLatin1(Components::emaildComponentEntrypoint));
        QCOMPARE(value.runtime.arguments,
                 QStringList{QStringLiteral("--run-service")});
        QVERIFY(Components::validateCurrentHostSupport(value).isEmpty());

        const auto parsedUser = Components::parseComponentManifest(
            Tests::readBytes(
                componentDirectory() + QStringLiteral("/manifest.json")
            ),
            Components::ComponentOrigin::User
        );
        QVERIFY(!parsedUser);

        const auto loaded = Components::SystemCatalog::load(
            QFileInfo(componentDirectory()).absolutePath()
        );
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        const auto *entry = loaded.catalog->find(emailComponentId);
        QVERIFY(entry);
        QCOMPARE(entry->packageDigest,
                 defaultState().components.value(emailComponentId).packageDigest);
        QCOMPARE(entry->packageDigest,
                 QStringLiteral(
                     "39c35b6b5caad8944041dc4e383c967bc6f24ddda9103d82cf26c2a22ee7a92c"));
    }

    void nearbyProcessManifestsRemainUnauthorized_data()
    {
        QTest::addColumn<int>("mutation");
        for (int mutation = 0; mutation < 7; ++mutation) {
            QTest::newRow(qPrintable(QString::number(mutation))) << mutation;
        }
    }

    void nearbyProcessManifestsRemainUnauthorized()
    {
        QFETCH(int, mutation);
        auto value = manifest();
        switch (mutation) {
        case 0:
            value.origin = Components::ComponentOrigin::User;
            break;
        case 1:
            value.id = QStringLiteral("org.example.email");
            break;
        case 2:
            value.runtime.entrypoint = QStringLiteral("other-program");
            break;
        case 3:
            value.runtime.arguments = {QStringLiteral("--arbitrary")};
            break;
        case 4:
            value.type = Components::ComponentType::ShellService;
            break;
        case 5:
            value.requestedCapabilities.append({
                .id = QStringLiteral("shell.files.read"),
                .reason = QStringLiteral("Read files"),
            });
            break;
        case 6:
            value.dependencies.append({
                .id = QStringLiteral("org.example.service"),
                .versionRequirement = QStringLiteral("1.0.0"),
            });
            break;
        }
        QVERIFY(!Components::validateCurrentHostSupport(value).isEmpty());
    }

    void availabilityDecoderRequiresExactEmaildAuthority()
    {
        auto state = defaultState();
        state.revision = 19;
        const QVariantMap properties{
            {QStringLiteral("Available"), true},
            {QStringLiteral("CatalogAvailable"), true},
            {QStringLiteral("Revision"), QVariant::fromValue<qulonglong>(19)},
            {QStringLiteral("CatalogDigest"), catalog().digest},
            {QStringLiteral("LoadState"), QStringLiteral("normal")},
        };
        const auto snapshot = [&] {
            return reply({
                Components::serializeComponentConfiguration(state),
                QVariant::fromValue<qulonglong>(state.revision),
                catalog().digest,
            });
        };

        const auto accepted = decodeApplicationAvailability(
            FirstPartyApplication::Emaild,
            properties,
            snapshot(),
            reply(emaildComponentFields())
        );
        QVERIFY(accepted.available);
        QVERIFY(accepted.enabled);
        QCOMPARE(accepted.revision, quint64(19));
        QCOMPARE(accepted.packageDigest,
                 state.components.value(emailComponentId).packageDigest);
        QVERIFY(accepted.settings.isEmpty());

        state.components[emailComponentId].enabled = false;
        const auto disabled = decodeApplicationAvailability(
            FirstPartyApplication::Emaild,
            properties,
            snapshot(),
            reply(emaildComponentFields())
        );
        QVERIFY(disabled.available);
        QVERIFY(!disabled.enabled);
        QCOMPARE(disabled.revision, quint64(19));

        auto nearby = emaildComponentFields();
        nearby[15] = QStringLiteral("arbitrary-program");
        const auto rejected = decodeApplicationAvailability(
            FirstPartyApplication::Emaild,
            properties,
            snapshot(),
            reply(nearby)
        );
        QVERIFY(!rejected.available);
        QCOMPARE(rejected.revision, quint64(0));
    }

    void separateApplicationsDoNotInheritMailAuthority_data()
    {
        QTest::addColumn<FirstPartyApplication>("app");
        QTest::newRow("Contactsd") << FirstPartyApplication::Contactsd;
        QTest::newRow("Files") << FirstPartyApplication::Files;
        QTest::newRow("Weather") << FirstPartyApplication::Weather;
        QTest::newRow("Clock") << FirstPartyApplication::Clock;
        QTest::newRow("Calculator") << FirstPartyApplication::Calculatord;
        QTest::newRow("Notepadd") << FirstPartyApplication::Notepadd;
    }

    void separateApplicationsDoNotInheritMailAuthority()
    {
        QFETCH(FirstPartyApplication, app);
        const auto &descriptor = firstPartyApplicationDescriptor(app);
        const auto state = defaultState();
        const QVariantMap properties{
            {QStringLiteral("Available"), true},
            {QStringLiteral("CatalogAvailable"), true},
            {QStringLiteral("Revision"), QVariant::fromValue<qulonglong>(state.revision)},
            {QStringLiteral("CatalogDigest"), catalog().digest},
        };
        const auto snapshot = reply({
            Components::serializeComponentConfiguration(state),
            QVariant::fromValue<qulonglong>(state.revision),
            catalog().digest,
        });
        auto fields = emaildComponentFields();
        const auto available = [&] {
            return decodeApplicationAvailability(app, properties, snapshot, reply(fields));
        };
        QVERIFY(!available().available);
        fields[15] = QString::fromLatin1(descriptor.entrypoint);
        QVERIFY(!available().available);
        fields[22] = catalog().entries.value(QString::fromLatin1(descriptor.componentId)).packageDigest;
        QVERIFY(available().available);
        QVERIFY(available().enabled);
        fields[16] = QStringList{QStringLiteral("--other")};
        QVERIFY(!available().available);
    }

    void legacyStateGainsOnlyEnabledEmaildAvailability()
    {
        auto previous = defaultState();
        previous.components.remove(emailComponentId);
        previous.revision = 73;
        previous.components[QString::fromLatin1(
            Components::calendardComponentId)].enabled = false;
        previous.components[QString::fromLatin1(
            Components::calendardComponentId)].settings = {
            {QStringLiteral("defaultView"), QStringLiteral("agenda")},
            {QStringLiteral("weekStart"), QStringLiteral("sunday")},
            {QStringLiteral("defaultDurationMinutes"), 90},
        };

        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto paths = Tests::componentPathsFor(root.path(), defaultsFile());
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));

        auto expected = previous;
        expected.components.insert(
            emailComponentId,
            defaultState().components.value(emailComponentId)
        );
        ++expected.revision;
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available && loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QCOMPARE(ComponentStore(paths).load(catalog()).state, expected);
    }

    void legacyStateAddsApplicationAndPreservesExistingChoices_data()
    {
        QTest::addColumn<QString>("id");
        QTest::newRow("Contactsd") << contactsComponentId;
        QTest::newRow("Files") << filesComponentId;
        QTest::newRow("Weather") << weatherdComponentId;
        QTest::newRow("Clock") << clockdComponentId;
        QTest::newRow("Calculator") << calculatordComponentId;
        QTest::newRow("Notepadd") << notepaddComponentId;
    }

    void legacyStateAddsApplicationAndPreservesExistingChoices()
    {
        QFETCH(QString, id);
        auto previous = defaultState();
        previous.components.remove(id);
        previous.components[emailComponentId].enabled = false;
        previous.revision = 32;
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto paths = Tests::componentPathsFor(root.path(), defaultsFile());
        const auto bytes = Components::serializeComponentConfiguration(previous);
        QVERIFY(Tests::writeBytes(paths.activeFile, bytes));
        QVERIFY(Tests::writeBytes(paths.recoveryFile, bytes));
        auto expected = previous;
        expected.components.insert(id, defaultState().components.value(id));
        ++expected.revision;
        const auto loaded = ComponentStore(paths).load(catalog());
        QVERIFY2(loaded.available && loaded.writable, qPrintable(loaded.error));
        QCOMPARE(loaded.state, expected);
        QCOMPARE(ComponentStore(paths).load(catalog()).state, expected);

        expected.components[id].enabled = false;
        ++expected.revision;
        QVERIFY(Tests::writeBytes(paths.activeFile, Components::serializeComponentConfiguration(expected)));
        QCOMPARE(ComponentStore(paths).load(catalog()).state, expected);
    }

    void allProtectedApplicationCombinationsPreservePriorSnapshots()
    {
        CatalogLoader loader;
        Searchd::GioApplicationCatalog source(loader);
        QCOMPARE(source.refresh(), Searchd::GioApplicationCatalogRefreshStatus::Published);
        const auto initial = source.snapshot();
        const auto apps = firstPartyApplications();
        for (unsigned mask = 0; mask < (1U << apps.size()); ++mask) {
            for (std::size_t i = 0; i < apps.size(); ++i)
                source.setProtectedApplicationEnabled(apps[i], mask & (1U << i));
            const auto view = source.snapshot();
            QVERIFY(view);
            QCOMPARE(view, source.snapshot());
            QCOMPARE(view->generation(), initial->generation());
            for (std::size_t i = 0; i < apps.size(); ++i) {
                const auto id = QString::fromLatin1(firstPartyApplicationDescriptor(apps[i]).desktopId);
                QCOMPARE(view->application(id) != nullptr, bool(mask & (1U << i)));
            }
            QCOMPARE(initial->applications().size(), 1);
        }
    }

    void searchProjectionAndFreshActivationAuthorityAreIndependent()
    {
        CatalogLoader loader;
        Searchd::GioApplicationCatalog source(loader);
        LaunchExecutor executor;
        bool calendarAuthorized = false;
        bool emailAuthorized = false;
        bool contactsAuthorized = false;
        bool filesAuthorized = false;
        bool notepaddAuthorized = false;
        int checks = 0;
        Searchd::GioApplicationActivationBackend backend(
            source,
            executor,
            [&](const FirstPartyApplication application) {
                ++checks;
                if (application == FirstPartyApplication::Contactsd) return contactsAuthorized;
                if (application == FirstPartyApplication::Files) return filesAuthorized;
                if (application == FirstPartyApplication::Notepadd) return notepaddAuthorized;
                return application == FirstPartyApplication::Calendard
                    ? calendarAuthorized
                    : emailAuthorized;
            }
        );

        QCOMPARE(source.refresh(),
                 Searchd::GioApplicationCatalogRefreshStatus::Published);
        QCOMPARE(source.snapshot()->applications().size(), 1);
        QVERIFY(!source.snapshot()->application(calendarDesktopId));
        QVERIFY(!source.snapshot()->application(emailDesktopId));

        source.setProtectedApplicationEnabled(
            FirstPartyApplication::Emaild, true);
        QCOMPARE(source.snapshot()->applications().size(), 2);
        QVERIFY(!source.snapshot()->application(calendarDesktopId));
        QVERIFY(source.snapshot()->application(emailDesktopId));
        const auto generation = source.snapshot()->generation();
        const Searchd::ApplicationActivationRequest emailRequest(
            generation, emailDesktopId);
        QCOMPARE(backend.activate(emailRequest).status(),
                 Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(checks, 1);
        QCOMPARE(executor.calls, 0);

        emailAuthorized = true;
        QCOMPARE(backend.activate(emailRequest).status(),
                 Searchd::ApplicationActivationStatus::Accepted);
        QCOMPARE(executor.calls, 1);

        source.setProtectedApplicationEnabled(
            FirstPartyApplication::Calendard, true);
        QCOMPARE(source.snapshot()->applications().size(), 3);
        QVERIFY(source.snapshot()->application(calendarDesktopId));
        source.setProtectedApplicationEnabled(
            FirstPartyApplication::Emaild, false);
        QCOMPARE(source.snapshot()->applications().size(), 2);
        QVERIFY(source.snapshot()->application(calendarDesktopId));
        QVERIFY(!source.snapshot()->application(emailDesktopId));
        QCOMPARE(backend.activate(emailRequest).status(),
                 Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(executor.calls, 1);

        const Searchd::ApplicationActivationRequest calendarRequest(
            generation, calendarDesktopId);
        QCOMPARE(backend.activate(calendarRequest).status(),
                 Searchd::ApplicationActivationStatus::EntryUnavailable);
        calendarAuthorized = true;
        QCOMPARE(backend.activate(calendarRequest).status(),
                 Searchd::ApplicationActivationStatus::Accepted);
        QCOMPARE(executor.calls, 2);

        QVERIFY(!source.snapshot()->application(contactsDesktopId));
        source.setProtectedApplicationEnabled(FirstPartyApplication::Contactsd, true);
        QVERIFY(source.snapshot()->application(contactsDesktopId));
        const Searchd::ApplicationActivationRequest contactsRequest(generation, contactsDesktopId);
        QCOMPARE(backend.activate(contactsRequest).status(),
                 Searchd::ApplicationActivationStatus::EntryUnavailable);
        contactsAuthorized = true;
        QCOMPARE(backend.activate(contactsRequest).status(),
                 Searchd::ApplicationActivationStatus::Accepted);
        source.setProtectedApplicationEnabled(FirstPartyApplication::Contactsd, false);
        QVERIFY(!source.snapshot()->application(contactsDesktopId));
        QCOMPARE(backend.activate(contactsRequest).status(),
                 Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(executor.calls, 3);

        QVERIFY(!source.snapshot()->application(filesDesktopId));
        source.setProtectedApplicationEnabled(FirstPartyApplication::Files, true);
        QVERIFY(source.snapshot()->application(filesDesktopId));
        const Searchd::ApplicationActivationRequest filesRequest(generation, filesDesktopId);
        QCOMPARE(backend.activate(filesRequest).status(),
                 Searchd::ApplicationActivationStatus::EntryUnavailable);
        filesAuthorized = true;
        QCOMPARE(backend.activate(filesRequest).status(),
                 Searchd::ApplicationActivationStatus::Accepted);
        source.setProtectedApplicationEnabled(FirstPartyApplication::Files, false);
        QVERIFY(!source.snapshot()->application(filesDesktopId));
        QCOMPARE(backend.activate(filesRequest).status(),
                 Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(executor.calls, 4);

        QVERIFY(!source.snapshot()->application(notepaddDesktopId));
        source.setProtectedApplicationEnabled(FirstPartyApplication::Notepadd, true);
        QVERIFY(source.snapshot()->application(notepaddDesktopId));
        const Searchd::ApplicationActivationRequest notepaddRequest(generation, notepaddDesktopId);
        QCOMPARE(backend.activate(notepaddRequest).status(),
                 Searchd::ApplicationActivationStatus::EntryUnavailable);
        notepaddAuthorized = true;
        QCOMPARE(backend.activate(notepaddRequest).status(),
                 Searchd::ApplicationActivationStatus::Accepted);
        source.setProtectedApplicationEnabled(FirstPartyApplication::Notepadd, false);
        QVERIFY(!source.snapshot()->application(notepaddDesktopId));
        QCOMPARE(backend.activate(notepaddRequest).status(),
                 Searchd::ApplicationActivationStatus::EntryUnavailable);
        QCOMPARE(executor.calls, 5);
    }
};

QTEST_GUILESS_MAIN(EmaildComponentTest)

#include "emaild_component_test.moc"
