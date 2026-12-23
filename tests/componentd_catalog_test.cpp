#include "componentd/system_catalog.h"

#include "componentd_test_fixture.h"

#include <QCryptographicHash>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtTest>
#include <QtEndian>

#include <array>

namespace {

const QString sourceComponentDirectory = QStringLiteral(
    HYPRSHELLD_SOURCE_COMPONENT_DIR
);

void addFramedValue(QCryptographicHash &hash, const QByteArray &value)
{
    std::array<uchar, sizeof(quint64)> encodedLength{};
    qToBigEndian<quint64>(
        static_cast<quint64>(value.size()),
        encodedLength.data()
    );
    hash.addData(QByteArrayView(
        reinterpret_cast<const char *>(encodedLength.data()),
        encodedLength.size()
    ));
    hash.addData(value);
}

QString expectedCatalogDigest(
    const HyprShelld::Components::SystemCatalog &catalog
)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const auto &componentId : catalog.componentIds()) {
        addFramedValue(hash, componentId.toUtf8());
        addFramedValue(
            hash,
            catalog.find(componentId)->packageDigest.toLatin1()
        );
    }
    return QString::fromLatin1(hash.result().toHex());
}

} // namespace

class ComponentdCatalogTest final : public QObject {
    Q_OBJECT

private slots:
    void validCatalogIsStableAndDerived()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        QString error;
        QVERIFY2(
            HyprShelld::Tests::createValidCatalog(
                root.path(),
                sourceComponentDirectory,
                error
            ),
            qPrintable(error)
        );

        const auto first = HyprShelld::Components::SystemCatalog::load(
            root.path()
        );
        QVERIFY2(first.ok(), qPrintable(first.error));
        const auto second = HyprShelld::Components::SystemCatalog::load(
            root.path()
        );
        QVERIFY2(second.ok(), qPrintable(second.error));

        const auto workspaceId = QString::fromLatin1(
            HyprShelld::Components::workspaceSwitcherId
        );
        const auto launcherId = QString::fromLatin1(
            HyprShelld::Components::launcherComponentId
        );
        const auto notificationsId = QString::fromLatin1(HyprShelld::Components::notificationsComponentId);
        const auto networkId = QString::fromLatin1(HyprShelld::Components::networkComponentId);
        const auto bluetoothId = QString::fromLatin1(HyprShelld::Components::bluetoothComponentId);
        const auto systemMonitorId = QString::fromLatin1(HyprShelld::Components::systemMonitorComponentId);
        const auto privacyId = QString::fromLatin1(HyprShelld::Components::privacyIndicatorComponentId);
        const auto keyboardLayoutId = QString::fromLatin1(HyprShelld::Components::keyboardLayoutComponentId);
        const auto keepAwakeId = QString::fromLatin1(HyprShelld::Components::keepAwakeComponentId);
        const auto nightLightId = QString::fromLatin1(HyprShelld::Components::nightLightComponentId);
        const auto scratchPadId = QString::fromLatin1(HyprShelld::Components::scratchPadComponentId);
        const auto weatherId = QString::fromLatin1(HyprShelld::Components::weatherComponentId);
        const auto activeWindowId = QString::fromLatin1(HyprShelld::Components::activeWindowComponentId);
        const auto mediaId = QString::fromLatin1(HyprShelld::Components::mediaComponentId);
        const auto trayId = QString::fromLatin1(HyprShelld::Components::systemTrayComponentId);
        const auto audioId = QString::fromLatin1(HyprShelld::Components::audioComponentId);
        const auto microphoneId = QString::fromLatin1(HyprShelld::Components::microphoneComponentId);
        const auto timeId = QString::fromLatin1(
            HyprShelld::Components::timeComponentId
        );
        QCOMPARE(
            first.catalog->componentIds(),
            QStringList({activeWindowId, audioId, bluetoothId,
                         QString::fromLatin1(HyprShelld::Components::calculatordComponentId),
                         QString::fromLatin1(HyprShelld::Components::calendardComponentId),
                         QString::fromLatin1(HyprShelld::Components::clockdComponentId),
                         QString::fromLatin1(HyprShelld::Components::contactsdComponentId),
                         QString::fromLatin1(HyprShelld::Components::emaildComponentId),
                         QString::fromLatin1(HyprShelld::Components::filesComponentId),
                         keepAwakeId, keyboardLayoutId, launcherId, mediaId, microphoneId, networkId, nightLightId,
                         QString::fromLatin1(HyprShelld::Components::notepaddComponentId), notificationsId,
                         QString::fromLatin1(HyprShelld::Components::powerComponentId),
                         privacyId, scratchPadId, systemMonitorId, trayId, timeId, weatherId,
                         QString::fromLatin1(HyprShelld::Components::weatherdComponentId), workspaceId})
        );
        QCOMPARE(
            first.catalog->catalogDigest(),
            second.catalog->catalogDigest()
        );
        QVERIFY(
            QRegularExpression(QStringLiteral("^[0-9a-f]{64}$"))
                .match(first.catalog->catalogDigest())
                .hasMatch()
        );

        const auto *entry = first.catalog->find(workspaceId);
        QVERIFY(entry != nullptr);
        QVERIFY(
            entry->manifest.origin
            == HyprShelld::Components::ComponentOrigin::System
        );
        QCOMPARE(entry->manifest.id, workspaceId);
        QVERIFY(!entry->settingsSchema.isEmpty());
        QCOMPARE(entry->packageDigest.size(), 64);
        QVERIFY(
            QRegularExpression(QStringLiteral("^[0-9a-f]{64}$"))
                .match(entry->packageDigest)
                .hasMatch()
        );
        QCOMPARE(
            entry->packageDigest,
            second.catalog->find(workspaceId)->packageDigest
        );
        const auto *launcher = first.catalog->find(launcherId);
        QVERIFY(launcher != nullptr);
        QCOMPARE(launcher->manifest.id, launcherId);
        QCOMPARE(
            launcher->manifest.runtime.factory,
            QLatin1StringView(
                HyprShelld::Components::launcherComponentFactory
            )
        );
        QVERIFY(launcher->settingsSchema.isEmpty());
        const auto *notifications = first.catalog->find(notificationsId);
        QVERIFY(notifications);
        QVERIFY(notifications->manifest.origin == HyprShelld::Components::ComponentOrigin::System);
        QCOMPARE(notifications->manifest.runtime.factory,
            QLatin1StringView(HyprShelld::Components::notificationsComponentFactory));
        QVERIFY(notifications->settingsSchema.isEmpty());
        QVERIFY(notifications->manifest.requestedCapabilities.isEmpty());
        const auto *tray = first.catalog->find(trayId);
        QVERIFY(tray);
        QVERIFY(tray->manifest.origin == HyprShelld::Components::ComponentOrigin::System);
        QCOMPARE(tray->manifest.runtime.factory,
            QLatin1StringView(HyprShelld::Components::systemTrayComponentFactory));
        QVERIFY(tray->settingsSchema.isEmpty());
        QVERIFY(tray->manifest.requestedCapabilities.isEmpty());
        for (const auto &id : {activeWindowId, audioId, microphoneId, bluetoothId, keyboardLayoutId,
                               mediaId, keepAwakeId, nightLightId, privacyId, scratchPadId, systemMonitorId, weatherId}) {
            const auto *entry = first.catalog->find(id);
            QVERIFY(entry);
            QVERIFY(entry->manifest.origin == HyprShelld::Components::ComponentOrigin::System);
            QCOMPARE(entry->manifest.runtime.factory, HyprShelld::Components::statusWidgetFactory(id));
            QVERIFY(!entry->settingsSchema.isEmpty());
            QVERIFY(entry->manifest.requestedCapabilities.isEmpty());
        }
        const auto *time = first.catalog->find(timeId);
        QVERIFY(time != nullptr);
        QCOMPARE(time->manifest.id, timeId);
        QCOMPARE(time->manifest.runtime.factory, QStringLiteral("time"));
        QVERIFY(!time->settingsSchema.isEmpty());
        QVERIFY(time->manifest.requestedCapabilities.isEmpty());
        QCOMPARE(
            first.catalog->catalogDigest(),
            expectedCatalogDigest(*first.catalog)
        );
    }

    void missingProtectedComponentIsRejected_data()
    {
        QTest::addColumn<QString>("id");
        QTest::addColumn<QString>("message");
        QTest::newRow("clockd") << QString::fromLatin1(HyprShelld::Components::clockdComponentId)
                                  << QStringLiteral("missing Clock application");
        QTest::newRow("calculatord") << QString::fromLatin1(HyprShelld::Components::calculatordComponentId)
                                  << QStringLiteral("missing Calculator application");
        QTest::newRow("bell") << QString::fromLatin1(HyprShelld::Components::notificationsComponentId)
                              << QStringLiteral("missing Notifications");
        QTest::newRow("network") << QString::fromLatin1(HyprShelld::Components::networkComponentId)
                                 << QStringLiteral("missing Network");
        QTest::newRow("bluetooth") << QString::fromLatin1(HyprShelld::Components::bluetoothComponentId)
                                    << QStringLiteral("missing Bluetooth");
        QTest::newRow("active-window") << QString::fromLatin1(HyprShelld::Components::activeWindowComponentId)
                                        << QStringLiteral("missing Active Window");
        QTest::newRow("privacy-indicator") << QString::fromLatin1(HyprShelld::Components::privacyIndicatorComponentId)
                                            << QStringLiteral("missing Privacy Indicator");
        QTest::newRow("keyboard-layout") << QString::fromLatin1(HyprShelld::Components::keyboardLayoutComponentId)
                                          << QStringLiteral("missing Keyboard Layout");
        QTest::newRow("keep-awake") << QString::fromLatin1(HyprShelld::Components::keepAwakeComponentId)
                                      << QStringLiteral("missing Keep Awake");
        QTest::newRow("night-light") << QString::fromLatin1(HyprShelld::Components::nightLightComponentId)
                                      << QStringLiteral("missing Night Light");
        QTest::newRow("scratch-pad") << QString::fromLatin1(HyprShelld::Components::scratchPadComponentId)
                                      << QStringLiteral("missing Scratch Pad");
        QTest::newRow("weather") << QString::fromLatin1(HyprShelld::Components::weatherComponentId)
                                      << QStringLiteral("missing Weather");
        QTest::newRow("system-monitor") << QString::fromLatin1(HyprShelld::Components::systemMonitorComponentId)
                                         << QStringLiteral("missing System Monitor");
        QTest::newRow("media") << QString::fromLatin1(HyprShelld::Components::mediaComponentId)
                                    << QStringLiteral("missing Media Player");
        QTest::newRow("power") << QString::fromLatin1(HyprShelld::Components::powerComponentId)
                                 << QStringLiteral("missing Power");
        QTest::newRow("tray") << QString::fromLatin1(HyprShelld::Components::systemTrayComponentId)
                              << QStringLiteral("missing System Tray");
        QTest::newRow("audio") << QString::fromLatin1(HyprShelld::Components::audioComponentId)
                              << QStringLiteral("missing Audio");
        QTest::newRow("microphone") << QString::fromLatin1(HyprShelld::Components::microphoneComponentId)
                              << QStringLiteral("missing Microphone");
    }

    void missingProtectedComponentIsRejected()
    {
        QFETCH(QString, id);
        QFETCH(QString, message);
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QString error;
        QVERIFY2(HyprShelld::Tests::createValidCatalog(
            root.path(), sourceComponentDirectory, error
        ), qPrintable(error));
        QDir directory(QDir(root.path()).filePath(id));
        QVERIFY(directory.removeRecursively());

        const auto loaded = HyprShelld::Components::SystemCatalog::load(root.path());
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(message));
    }

    void missingProtectedLauncherIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        QString error;
        QVERIFY2(
            HyprShelld::Tests::createValidCatalog(
                root.path(),
                sourceComponentDirectory,
                error
            ),
            qPrintable(error)
        );
        QDir launcherDirectory(
            HyprShelld::Tests::launcherComponentDirectory(root.path())
        );
        QVERIFY(launcherDirectory.removeRecursively());

        const auto loaded = HyprShelld::Components::SystemCatalog::load(
            root.path()
        );
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("missing the Launcher")));
    }

    void missingProtectedTimeIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QString error;
        QVERIFY2(HyprShelld::Tests::createValidCatalog(
            root.path(), sourceComponentDirectory, error
        ), qPrintable(error));
        QDir timeDirectory(HyprShelld::Tests::timeComponentDirectory(root.path()));
        QVERIFY(timeDirectory.removeRecursively());
        const auto loaded = HyprShelld::Components::SystemCatalog::load(root.path());
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("missing Time")));
    }

    void missingProtectedCalendardIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QString error;
        QVERIFY2(HyprShelld::Tests::createValidCatalog(
            root.path(), sourceComponentDirectory, error
        ), qPrintable(error));
        QDir directory(HyprShelld::Tests::calendardComponentDirectory(root.path()));
        QVERIFY(directory.removeRecursively());
        const auto loaded = HyprShelld::Components::SystemCatalog::load(root.path());
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("missing Calendard")));
    }

    void missingProtectedContactsdIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QString error;
        QVERIFY2(HyprShelld::Tests::createValidCatalog(
            root.path(), sourceComponentDirectory, error
        ), qPrintable(error));
        QDir directory(HyprShelld::Tests::contactsdComponentDirectory(root.path()));
        QVERIFY(directory.removeRecursively());
        const auto loaded = HyprShelld::Components::SystemCatalog::load(root.path());
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("missing Contactsd")));
    }

    void missingProtectedFilesIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QString error;
        QVERIFY2(HyprShelld::Tests::createValidCatalog(
            root.path(), sourceComponentDirectory, error
        ), qPrintable(error));
        QDir directory(HyprShelld::Tests::filesComponentDirectory(root.path()));
        QVERIFY(directory.removeRecursively());
        const auto loaded = HyprShelld::Components::SystemCatalog::load(root.path());
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("missing Files")));
    }

    void missingProtectedNotepaddIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QString error;
        QVERIFY2(HyprShelld::Tests::createValidCatalog(
            root.path(), sourceComponentDirectory, error
        ), qPrintable(error));
        QDir directory(HyprShelld::Tests::notepaddComponentDirectory(root.path()));
        QVERIFY(directory.removeRecursively());
        const auto loaded = HyprShelld::Components::SystemCatalog::load(root.path());
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("missing Notepadd")));
    }

    void missingProtectedEmaildIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QString error;
        QVERIFY2(HyprShelld::Tests::createValidCatalog(
            root.path(), sourceComponentDirectory, error
        ), qPrintable(error));
        QDir directory(HyprShelld::Tests::emaildComponentDirectory(root.path()));
        QVERIFY(directory.removeRecursively());
        const auto loaded = HyprShelld::Components::SystemCatalog::load(root.path());
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("missing Emaild")));
    }

    void schemaBytesParticipateInPackageAndCatalogDigests()
    {
        QTemporaryDir firstRoot;
        QTemporaryDir secondRoot;
        QVERIFY(firstRoot.isValid());
        QVERIFY(secondRoot.isValid());

        QString error;
        QVERIFY2(
            HyprShelld::Tests::createValidCatalog(
                firstRoot.path(),
                sourceComponentDirectory,
                error
            ),
            qPrintable(error)
        );
        QVERIFY2(
            HyprShelld::Tests::createValidCatalog(
                secondRoot.path(),
                sourceComponentDirectory,
                error
            ),
            qPrintable(error)
        );

        const auto secondSchema = HyprShelld::Tests::componentDirectory(
                                      secondRoot.path()
                                  )
            + QStringLiteral("/settings.schema.json");
        auto schema = HyprShelld::Tests::readFile(secondSchema, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        schema.append('\n');
        QVERIFY2(
            HyprShelld::Tests::replaceFile(secondSchema, schema, error),
            qPrintable(error)
        );

        const auto first = HyprShelld::Components::SystemCatalog::load(
            firstRoot.path()
        );
        const auto second = HyprShelld::Components::SystemCatalog::load(
            secondRoot.path()
        );
        QVERIFY2(first.ok(), qPrintable(first.error));
        QVERIFY2(second.ok(), qPrintable(second.error));

        const auto id = QString::fromLatin1(
            HyprShelld::Components::workspaceSwitcherId
        );
        QVERIFY(
            first.catalog->find(id)->packageDigest
            != second.catalog->find(id)->packageDigest
        );
        QVERIFY(
            first.catalog->catalogDigest()
            != second.catalog->catalogDigest()
        );
    }

    void malformedManifestIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        QString error;
        QVERIFY2(
            HyprShelld::Tests::createValidCatalog(
                root.path(),
                sourceComponentDirectory,
                error
            ),
            qPrintable(error)
        );

        const auto path = HyprShelld::Tests::componentDirectory(root.path())
            + QStringLiteral("/manifest.json");
        auto manifest = HyprShelld::Tests::readFile(path, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto manifestVersion = QByteArrayLiteral(
            "\"manifestVersion\": 1,"
        );
        QVERIFY(manifest.contains(manifestVersion));
        manifest.replace(
            manifestVersion,
            QByteArrayLiteral(
                "\"manifestVersion\": 1,\n  \"manifestVersion\": 1,"
            )
        );
        QVERIFY2(
            HyprShelld::Tests::replaceFile(path, manifest, error),
            qPrintable(error)
        );

        const auto loaded = HyprShelld::Components::SystemCatalog::load(
            root.path()
        );
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("duplicate"), Qt::CaseInsensitive));
    }

    void duplicateManifestIdIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        QString error;
        QVERIFY2(
            HyprShelld::Tests::createValidCatalog(
                root.path(),
                sourceComponentDirectory,
                error
            ),
            qPrintable(error)
        );

        const auto duplicate = root.path()
            + QStringLiteral(
                "/io.github.coastlinesec.hyprshelld.workspace-switcher-copy"
            );
        QVERIFY(QDir().mkpath(duplicate));
        QVERIFY2(
            HyprShelld::Tests::copyFile(
                sourceComponentDirectory + QStringLiteral("/manifest.json"),
                duplicate + QStringLiteral("/manifest.json"),
                error
            ),
            qPrintable(error)
        );
        QVERIFY2(
            HyprShelld::Tests::copyFile(
                sourceComponentDirectory
                    + QStringLiteral("/settings.schema.json"),
                duplicate + QStringLiteral("/settings.schema.json"),
                error
            ),
            qPrintable(error)
        );

        const auto loaded = HyprShelld::Components::SystemCatalog::load(
            root.path()
        );
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("Duplicate system component ID")));
    }

    void mismatchedDirectoryAndMalformedSchemaAreRejected()
    {
        QTemporaryDir wrongDirectoryRoot;
        QVERIFY(wrongDirectoryRoot.isValid());

        QString error;
        const auto wrongDirectory = wrongDirectoryRoot.path()
            + QStringLiteral(
                "/io.github.coastlinesec.hyprshelld.workspace-switcher-copy"
            );
        QVERIFY(QDir().mkpath(wrongDirectory));
        QVERIFY2(
            HyprShelld::Tests::copyFile(
                sourceComponentDirectory + QStringLiteral("/manifest.json"),
                wrongDirectory + QStringLiteral("/manifest.json"),
                error
            ),
            qPrintable(error)
        );
        QVERIFY2(
            HyprShelld::Tests::copyFile(
                sourceComponentDirectory
                    + QStringLiteral("/settings.schema.json"),
                wrongDirectory + QStringLiteral("/settings.schema.json"),
                error
            ),
            qPrintable(error)
        );

        auto loaded = HyprShelld::Components::SystemCatalog::load(
            wrongDirectoryRoot.path()
        );
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(
            QStringLiteral("directory does not match manifest ID")
        ));

        QTemporaryDir malformedSchemaRoot;
        QVERIFY(malformedSchemaRoot.isValid());
        QVERIFY2(
            HyprShelld::Tests::createValidCatalog(
                malformedSchemaRoot.path(),
                sourceComponentDirectory,
                error
            ),
            qPrintable(error)
        );
        const auto schemaPath = HyprShelld::Tests::componentDirectory(
                                    malformedSchemaRoot.path()
                                )
            + QStringLiteral("/settings.schema.json");
        QVERIFY2(
            HyprShelld::Tests::replaceFile(
                schemaPath,
                QByteArrayLiteral("{\"schemaVersion\":1,\"schemaVersion\":1}"),
                error
            ),
            qPrintable(error)
        );

        loaded = HyprShelld::Components::SystemCatalog::load(
            malformedSchemaRoot.path()
        );
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("duplicate"), Qt::CaseInsensitive));
    }

    void unexpectedAndLinkedContentIsRejected()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        QString error;
        QVERIFY2(
            HyprShelld::Tests::createValidCatalog(
                root.path(),
                sourceComponentDirectory,
                error
            ),
            qPrintable(error)
        );

        const auto component = HyprShelld::Tests::componentDirectory(root.path());
        QFile unexpected(component + QStringLiteral("/payload.qml"));
        QVERIFY(unexpected.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        QCOMPARE(unexpected.write(QByteArrayLiteral("Item {}")), 7);
        unexpected.close();

        auto loaded = HyprShelld::Components::SystemCatalog::load(root.path());
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("Unexpected system component contents")));

        QVERIFY(unexpected.remove());
        const auto schemaPath = component
            + QStringLiteral("/settings.schema.json");
        QVERIFY(QFile::remove(schemaPath));
        QTemporaryFile externalSchema;
        QVERIFY(externalSchema.open());
        QCOMPARE(
            externalSchema.write(
                QByteArrayLiteral("{\"schemaVersion\":1,\"settings\":[]}")
            ),
            33
        );
        QVERIFY(externalSchema.flush());
        QVERIFY(QFile::link(externalSchema.fileName(), schemaPath));

        loaded = HyprShelld::Components::SystemCatalog::load(root.path());
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error.contains(QStringLiteral("symbolic link")));
    }
};

QTEST_APPLESS_MAIN(ComponentdCatalogTest)

#include "componentd_catalog_test.moc"
