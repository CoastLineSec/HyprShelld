#include "component_manager1_adaptor.h"
#include "component-inspector/package_inspector.h"
#include "component_folder_inbox.h"
#include "component/package_inspection_report.h"
#include "component_inspection_sessions.h"
#include "component_inspector_launcher.h"
#include "component_manager_service.h"
#include "componentd_test_fixture.h"
#include "system_catalog.h"
#include "user_package_store.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include "shared_runtime_fixture.h"
#include <QtTest>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <utility>

namespace {

constexpr auto busName = "org.hyprshelld.ComponentManager1";
constexpr auto objectPath = "/org/hyprshelld/ComponentManager1";
constexpr auto interfaceName = "org.hyprshelld.ComponentManager1";

const QString sourceComponentDirectory = QStringLiteral(
    HYPRSHELLD_SOURCE_COMPONENT_DIR
);

const QString userComponentId = QStringLiteral("org.example.catalog-watch");

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()
    );
}

bool writeInspectionFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(bytes) == bytes.size() && file.flush();
}

bool writeFolderFixture(const QString &directory, const QString &label = QStringLiteral("Catalog watch"),
                        const QString &version = QStringLiteral("1.0.0"),
                        const QString &id = userComponentId)
{
    const auto payload = QJsonDocument(QJsonObject{
        {QStringLiteral("documentVersion"), 1},
        {QStringLiteral("type"), QStringLiteral("text-pill")},
        {QStringLiteral("text"), QJsonObject{{QStringLiteral("literal"), label}}},
    }).toJson(QJsonDocument::Compact);
    const auto manifestBytes = QJsonDocument(QJsonObject{
        {QStringLiteral("manifestVersion"), 1},
        {QStringLiteral("id"), id},
        {QStringLiteral("version"), version},
        {QStringLiteral("type"), QStringLiteral("bar-widget")},
        {QStringLiteral("name"), QStringLiteral("Catalog watcher fixture")},
        {QStringLiteral("description"),
         QStringLiteral("Exercises catalog change publication.")},
        {QStringLiteral("authors"), QJsonArray{
             QJsonObject{{QStringLiteral("name"), QStringLiteral("Fixture")}},
         }},
        {QStringLiteral("license"), QStringLiteral("MIT")},
        {QStringLiteral("componentApiVersion"), QStringLiteral("1.0")},
        {QStringLiteral("runtime"), QJsonObject{
             {QStringLiteral("kind"), QStringLiteral("declarative-v1")},
             {QStringLiteral("entrypoint"),
              QStringLiteral("payload/widget.json")},
         }},
        {QStringLiteral("requestedCapabilities"), QJsonArray{}},
    }).toJson(QJsonDocument::Compact);
    const auto integrityBytes = QJsonDocument(QJsonObject{
        {QStringLiteral("integrityVersion"), 1},
        {QStringLiteral("algorithm"), QStringLiteral("sha256")},
        {QStringLiteral("files"), QJsonObject{
             {QStringLiteral("manifest.json"), sha256(manifestBytes)},
             {QStringLiteral("payload/widget.json"), sha256(payload)},
         }},
    }).toJson(QJsonDocument::Compact);

    return QDir().mkpath(directory + QStringLiteral("/payload"))
        && writeInspectionFile(directory + QStringLiteral("/manifest.json"), manifestBytes)
        && writeInspectionFile(directory + QStringLiteral("/integrity.json"), integrityBytes)
        && writeInspectionFile(directory + QStringLiteral("/payload/widget.json"), payload);
}

class FakeInspectorLauncher final
    : public HyprShelld::ComponentInspectorLauncher {
public:
    using ComponentInspectorLauncher::ComponentInspectorLauncher;

    bool start(
        const HyprShelld::ComponentInspectorLaunchRequest &request,
        Completion completion,
        QString &error
    ) override
    {
        QFile archive(request.spoolPath);
        QFile bundle(request.materializedPath);
        if (!archive.open(QIODevice::ReadOnly) || !bundle.open(QIODevice::WriteOnly)) {
            error = QStringLiteral("Could not open the test inspection descriptors");
            return false;
        }
        const auto inspected = HyprShelld::Components::inspectComponentPackage(
            archive.handle(), request.token, request.archiveDigest, &bundle);
        const bool ok = inspected && writeInspectionFile(request.reportPath,
            HyprShelld::Components::serializePackageInspectionReport(*inspected.report));
        if (!inspected && !inspected.errors.isEmpty()) {
            const auto &reason = inspected.errors.first();
            writeInspectionFile(request.reportPath, QJsonDocument(QJsonObject{
                {QStringLiteral("errorVersion"), 1},
                {QStringLiteral("errors"), QJsonArray{QJsonObject{
                    {QStringLiteral("code"), reason.code}, {QStringLiteral("message"), reason.message}}}}
            }).toJson(QJsonDocument::Compact));
        }
        QTimer::singleShot(0, this, [completion = std::move(completion), ok]() mutable {
            completion({.success = ok, .errorMessage = ok ? QString() : QStringLiteral("Invalid test package")});
        });
        return true;
    }

    void cancel(const QString &) override { }
};

class DbusSignalWatcher final : public QObject {
    Q_OBJECT

public slots:
    void propertiesChanged(
        const QString &interface,
        const QVariantMap &changed,
        const QStringList &invalidated
    )
    {
        emit propertiesChangeObserved(interface, changed, invalidated);
    }

    void packageInspectionFinished(
        const QString &token,
        const QByteArray &review,
        const QString &errorCode,
        const QString &errorMessage
    )
    {
        emit inspectionObserved(token, review, errorCode, errorMessage);
    }

signals:
    void propertiesChangeObserved(
        const QString &interface,
        const QVariantMap &changed,
        const QStringList &invalidated
    );
    void inspectionObserved(
        const QString &token,
        const QByteArray &review,
        const QString &errorCode,
        const QString &errorMessage
    );
};

int executeService(HyprShelld::ComponentManagerService &service)
{
    auto connection = QDBusConnection::sessionBus();
    const ComponentManager1Adaptor adaptor(&service);
    if (!connection.registerObject(
            QString::fromLatin1(objectPath),
            &service,
            QDBusConnection::ExportAdaptors
        )
        || !connection.registerService(QString::fromLatin1(busName))) {
        return EXIT_FAILURE;
    }
    return QCoreApplication::exec();
}

int serveCatalog(const QString &root)
{
    auto connection = QDBusConnection::sessionBus();
    if (!connection.isConnected()) {
        return EXIT_FAILURE;
    }

    auto loaded = HyprShelld::Components::SystemCatalog::load(root);
    if (!loaded.ok()) {
        return EXIT_FAILURE;
    }

    HyprShelld::ComponentManagerService service(
        std::move(*loaded.catalog)
    );
    return executeService(service);
}

class TestActivationSettings final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.ComponentConfig1")
public:
    explicit TestActivationSettings(QString blockedFile) : blockedFile_(std::move(blockedFile)) {}
public slots:
    int ClearCount() const { return clearCount_; }
    bool ClearPackageActivation(const QString &id, const QString &, const QString &catalogDigest)
    {
        ++clearCount_;
        return !id.isEmpty() && catalogDigest.size() == 64 && !QFileInfo::exists(blockedFile_);
    }
private:
    QString blockedFile_;
    int clearCount_ = 0;
};

int serveUserCatalog(const QString &root, const QString &storageRoot)
{
    qputenv("XDG_DATA_HOME", QFile::encodeName(storageRoot + QStringLiteral("/xdg-data")));
    auto connection = QDBusConnection::sessionBus();
    TestActivationSettings settings(storageRoot + QStringLiteral("/block-reset"));
    if (!connection.isConnected()
        || !connection.registerObject(QStringLiteral("/org/hyprshelld/Config1/Components"),
                                      &settings, QDBusConnection::ExportAllSlots)
        || !connection.registerService(QStringLiteral("org.hyprshelld.Config1"))) {
        return EXIT_FAILURE;
    }

    auto loaded = HyprShelld::Components::SystemCatalog::load(root);
    if (!loaded.ok()) {
        return EXIT_FAILURE;
    }

    auto store = std::make_unique<
        HyprShelld::Components::UserPackageStore
    >(
        QDir(storageRoot).filePath(QStringLiteral("data")),
        QDir(storageRoot).filePath(QStringLiteral("state"))
    );
    auto sessions = std::make_unique<
        HyprShelld::ComponentInspectionSessions
    >(
        QDir(storageRoot).filePath(QStringLiteral("spool")),
        std::make_unique<FakeInspectorLauncher>()
    );
    HyprShelld::ComponentManagerService service(
        std::move(*loaded.catalog),
        std::move(store),
        std::move(sessions),
        connection
    );
    return executeService(service);
}

bool isRegistered()
{
    const auto *busInterface = QDBusConnection::sessionBus().interface();
    if (busInterface == nullptr) {
        return false;
    }
    const auto reply = busInterface->isServiceRegistered(
        QString::fromLatin1(busName)
    );
    return reply.isValid() && reply.value();
}

} // namespace

class ComponentdDbusTest final : public QObject {
    Q_OBJECT

private slots:
    void sharedRuntimePrivacy_data() { sharedRuntimePrivacyData(); }

    void sharedRuntimePrivacy()
    {
        checkSharedRuntimePrivacy([&](const QTemporaryDir &runtime) {
            HyprShelld::ComponentInspectionSessions sessions(runtime.filePath("hyprshelld/component-inspections"),
                std::make_unique<FakeInspectorLauncher>());
            QVERIFY(QFileInfo(runtime.filePath("hyprshelld/component-inspections")).isDir());
        });
    }

    void cleanup()
    {
        stopService();
    }

    void catalogIsDigestGuardedAndFullyTyped()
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
        QVERIFY2(startService(root.path(), error), qPrintable(error));

        auto listCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("ListComponents")
        );
        const auto listReply = QDBusConnection::sessionBus().call(listCall);
        QCOMPARE(listReply.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(listReply.arguments().size(), 2);

        const auto id = QString::fromLatin1(
            HyprShelld::Components::workspaceSwitcherId
        );
        const auto launcherId = QString::fromLatin1(
            HyprShelld::Components::launcherComponentId
        );
        const auto timeId = QString::fromLatin1(
            HyprShelld::Components::timeComponentId
        );
        QCOMPARE(
            listReply.arguments().at(0).toStringList(),
            QStringList({QString::fromLatin1(HyprShelld::Components::activeWindowComponentId),
                         QString::fromLatin1(HyprShelld::Components::audioComponentId),
                         QString::fromLatin1(HyprShelld::Components::bluetoothComponentId),
                         QString::fromLatin1(HyprShelld::Components::calculatordComponentId),
                         QString::fromLatin1(HyprShelld::Components::calendardComponentId),
                         QString::fromLatin1(HyprShelld::Components::clockdComponentId),
                         QString::fromLatin1(HyprShelld::Components::contactsdComponentId),
                         QString::fromLatin1(HyprShelld::Components::emaildComponentId),
                         QString::fromLatin1(HyprShelld::Components::filesComponentId),
                         QString::fromLatin1(HyprShelld::Components::keepAwakeComponentId),
                         QString::fromLatin1(HyprShelld::Components::keyboardLayoutComponentId),
                         launcherId, QString::fromLatin1(HyprShelld::Components::mediaComponentId),
                         QString::fromLatin1(HyprShelld::Components::microphoneComponentId),
                         QString::fromLatin1(HyprShelld::Components::networkComponentId),
                         QString::fromLatin1(HyprShelld::Components::nightLightComponentId),
                         QString::fromLatin1(HyprShelld::Components::notepaddComponentId),
                         QString::fromLatin1(HyprShelld::Components::notificationsComponentId),
                         QString::fromLatin1(HyprShelld::Components::powerComponentId),
                         QString::fromLatin1(HyprShelld::Components::privacyIndicatorComponentId),
                         QString::fromLatin1(HyprShelld::Components::scratchPadComponentId),
                         QString::fromLatin1(HyprShelld::Components::systemMonitorComponentId),
                         QString::fromLatin1(HyprShelld::Components::systemTrayComponentId), timeId,
                         QString::fromLatin1(HyprShelld::Components::weatherComponentId),
                         QString::fromLatin1(HyprShelld::Components::weatherdComponentId), id})
        );
        const auto catalogDigest = listReply.arguments().at(1).toString();
        QVERIFY(
            QRegularExpression(QStringLiteral("^[0-9a-f]{64}$"))
                .match(catalogDigest)
                .hasMatch()
        );

        auto getCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("GetComponent")
        );
        getCall.setArguments({id, catalogDigest});
        const auto getReply = QDBusConnection::sessionBus().call(getCall);
        QCOMPARE(getReply.type(), QDBusMessage::ReplyMessage);
        const auto fields = getReply.arguments();
        QCOMPARE(fields.size(), 25);
        QCOMPARE(fields.at(0).toUInt(), 1U);
        QCOMPARE(fields.at(1).toString(), QStringLiteral("bar-widget"));
        QCOMPARE(fields.at(2).toString(), QStringLiteral("0.2.0"));
        QCOMPARE(fields.at(3).toString(), QStringLiteral("Workspace Switcher"));
        QCOMPARE(
            fields.at(4).toString(),
            QStringLiteral(
                "Shows the workspaces on each monitor and lets the user activate them."
            )
        );
        QCOMPARE(fields.at(5).toStringList(), QStringList{QStringLiteral("CoastLineSec")});
        QCOMPARE(fields.at(6).toStringList(), QStringList{QString()});
        QCOMPARE(
            fields.at(7).toStringList(),
            QStringList{QStringLiteral("https://github.com/CoastLineSec/HyprShelld")}
        );
        QCOMPARE(
            fields.at(11).toString(),
            QStringLiteral(
                "https://github.com/CoastLineSec/HyprShelld/issues"
            )
        );
        QCOMPARE(fields.at(12).toString(), QStringLiteral("1.0"));
        QCOMPARE(fields.at(13).toString(), QStringLiteral("builtin-v1"));
        QCOMPARE(fields.at(14).toString(), QStringLiteral("workspace-switcher"));
        QCOMPARE(fields.at(15).toString(), QString());
        QVERIFY(!fields.at(17).toByteArray().isEmpty());
        QCOMPARE(
            fields.at(18).toStringList(),
            QStringList({
                QStringLiteral("shell.workspaces.activate"),
                QStringLiteral("shell.workspaces.read"),
            })
        );
        QVERIFY(
            QRegularExpression(QStringLiteral("^[0-9a-f]{64}$"))
                .match(fields.at(22).toString())
                .hasMatch()
        );
        QCOMPARE(fields.at(23).toString(), QStringLiteral("system"));
        QCOMPARE(fields.at(24).toBool(), false);

        getCall.setArguments({launcherId, catalogDigest});
        const auto launcherReply = QDBusConnection::sessionBus().call(
            getCall
        );
        QCOMPARE(launcherReply.type(), QDBusMessage::ReplyMessage);
        const auto launcherFields = launcherReply.arguments();
        QCOMPARE(launcherFields.size(), 25);
        QCOMPARE(launcherFields.at(3).toString(), QStringLiteral("Launcher"));
        QCOMPARE(
            launcherFields.at(14).toString(),
            QStringLiteral("launcher")
        );
        QVERIFY(launcherFields.at(17).toByteArray().isEmpty());
        QCOMPARE(
            launcherFields.at(18).toStringList(),
            QStringList{QStringLiteral("shell.launcher.open")}
        );
        QCOMPARE(launcherFields.at(23).toString(), QStringLiteral("system"));
        QCOMPARE(launcherFields.at(24).toBool(), false);

        getCall.setArguments({timeId, catalogDigest});
        const auto timeReply = QDBusConnection::sessionBus().call(getCall);
        QCOMPARE(timeReply.type(), QDBusMessage::ReplyMessage);
        const auto timeFields = timeReply.arguments();
        QCOMPARE(timeFields.size(), 25);
        QCOMPARE(timeFields.at(3).toString(), QStringLiteral("Date & Time"));
        QCOMPARE(timeFields.at(14).toString(), QStringLiteral("time"));
        QVERIFY(!timeFields.at(17).toByteArray().isEmpty());
        QVERIFY(timeFields.at(18).toStringList().isEmpty());
        QCOMPARE(timeFields.at(23).toString(), QStringLiteral("system"));
        QCOMPARE(timeFields.at(24).toBool(), false);

        auto runtimeCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("GetDeclarativeRuntime")
        );
        runtimeCall.setArguments({id, fields.at(22), catalogDigest});
        const auto runtimeReply = QDBusConnection::sessionBus().call(
            runtimeCall
        );
        QCOMPARE(runtimeReply.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            runtimeReply.errorName(),
            QStringLiteral(
                "org.hyprshelld.ComponentManager1.Error.RuntimeUnavailable"
            )
        );

        auto propertyCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QStringLiteral("org.freedesktop.DBus.Properties"),
            QStringLiteral("Get")
        );
        propertyCall.setArguments({
            QString::fromLatin1(interfaceName),
            QStringLiteral("CatalogDigest"),
        });
        const auto propertyReply = QDBusConnection::sessionBus().call(
            propertyCall
        );
        QCOMPARE(propertyReply.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(propertyReply.arguments().size(), 1);
        QCOMPARE(
            qvariant_cast<QDBusVariant>(propertyReply.arguments().at(0))
                .variant()
                .toString(),
            catalogDigest
        );
    }

    void staleAndUnknownRequestsUseTypedErrors()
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
        QVERIFY2(startService(root.path(), error), qPrintable(error));

        auto listCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("ListComponents")
        );
        const auto listReply = QDBusConnection::sessionBus().call(listCall);
        QCOMPARE(listReply.type(), QDBusMessage::ReplyMessage);
        const auto catalogDigest = listReply.arguments().at(1).toString();
        QVERIFY(
            QRegularExpression(QStringLiteral("^[0-9a-f]{64}$"))
                .match(catalogDigest)
                .hasMatch()
        );
        auto staleDigest = catalogDigest;
        staleDigest[0] = staleDigest.at(0) == QLatin1Char('0')
            ? QLatin1Char('1')
            : QLatin1Char('0');

        auto getCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("GetComponent")
        );
        getCall.setArguments({
            QString::fromLatin1(HyprShelld::Components::workspaceSwitcherId),
            staleDigest,
        });
        auto reply = QDBusConnection::sessionBus().call(getCall);
        QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            reply.errorName(),
            QStringLiteral(
                "org.hyprshelld.ComponentManager1.Error.StaleCatalogDigest"
            )
        );

        getCall.setArguments({
            QStringLiteral("org.example.missing"),
            catalogDigest,
        });
        reply = QDBusConnection::sessionBus().call(getCall);
        QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            reply.errorName(),
            QStringLiteral(
                "org.hyprshelld.ComponentManager1.Error.UnknownComponent"
            )
        );

        auto unsupportedCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("Install")
        );
        reply = QDBusConnection::sessionBus().call(unsupportedCall);
        QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            reply.errorName(),
            QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod")
        );
    }

    void catalogDigestChangesReachIndependentWatcherOnInstallAndRemove()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto catalogRoot = root.filePath(QStringLiteral("catalog"));
        const auto storageRoot = root.filePath(QStringLiteral("storage"));

        QString error;
        QVERIFY2(
            HyprShelld::Tests::createValidCatalog(
                catalogRoot,
                sourceComponentDirectory,
                error
            ),
            qPrintable(error)
        );
        QVERIFY2(
            startUserService(catalogRoot, storageRoot, error),
            qPrintable(error)
        );

        auto client = QDBusConnection::sessionBus();
        const auto watcherConnectionName = QStringLiteral(
            "hyprshelld-componentd-properties-%1"
        ).arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
        auto watcherConnection = QDBusConnection::connectToBus(
            QDBusConnection::SessionBus,
            watcherConnectionName
        );
        QVERIFY(watcherConnection.isConnected());
        QVERIFY(client.baseService() != watcherConnection.baseService());

        DbusSignalWatcher propertyWatcher;
        DbusSignalWatcher inspectionWatcher;
        QVERIFY(watcherConnection.connect(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QStringLiteral("org.freedesktop.DBus.Properties"),
            QStringLiteral("PropertiesChanged"),
            &propertyWatcher,
            SLOT(propertiesChanged(QString,QVariantMap,QStringList))
        ));
        QVERIFY(client.connect(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("PackageInspectionFinished"),
            &inspectionWatcher,
            SLOT(packageInspectionFinished(QString,QByteArray,QString,QString))
        ));
        QSignalSpy propertySpy(
            &propertyWatcher,
            &DbusSignalWatcher::propertiesChangeObserved
        );
        QSignalSpy inspectionSpy(
            &inspectionWatcher,
            &DbusSignalWatcher::inspectionObserved
        );
        QVERIFY(propertySpy.isValid());
        QVERIFY(inspectionSpy.isValid());

        auto listCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("ListComponents")
        );
        const auto listReply = client.call(listCall);
        QCOMPARE(listReply.type(), QDBusMessage::ReplyMessage);
        const auto initialDigest = listReply.arguments().at(1).toString();

        const auto archivePath = root.filePath(QStringLiteral("fixture.pkg"));
        const auto folderName = QStringLiteral("source");
        // The inbox and its parent must both be private, even with a shared system temp directory.
        QTemporaryDir inbox(root.filePath(QStringLiteral("plugins-XXXXXX")));
        QVERIFY(inbox.isValid());
        QVERIFY(writeFolderFixture(inbox.filePath(folderName)));
        QString archiveDigest;
        const auto snapshot = HyprShelld::snapshotComponentFolder(inbox.path(), folderName, archiveDigest, error);
        QVERIFY2(snapshot != nullptr, qPrintable(error));
        const auto archiveBytes = snapshot->readAll();
        {
            QFile archive(archivePath);
            QVERIFY(archive.open(QIODevice::WriteOnly | QIODevice::NewOnly));
            QCOMPARE(archive.write(archiveBytes), archiveBytes.size());
            QVERIFY(archive.flush());
        }
        QFile archive(archivePath);
        QVERIFY(archive.open(QIODevice::ReadOnly));
        const QDBusUnixFileDescriptor descriptor(archive.handle());
        QVERIFY(descriptor.isValid());

        auto beginCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("BeginPackageInspection")
        );
        beginCall.setArguments({QVariant::fromValue(descriptor)});
        const auto beginReply = client.call(beginCall);
        QCOMPARE(beginReply.type(), QDBusMessage::ReplyMessage);
        const auto token = beginReply.arguments().constFirst().toString();
        QVERIFY(
            QRegularExpression(QStringLiteral("^[0-9a-f]{32}$"))
                .match(token)
                .hasMatch()
        );

        QTRY_COMPARE_WITH_TIMEOUT(inspectionSpy.size(), 1, 3000);
        const auto inspection = inspectionSpy.takeFirst();
        QCOMPARE(inspection.at(0).toString(), token);
        QCOMPARE(inspection.at(2).toString(), QString());
        QCOMPARE(inspection.at(3).toString(), QString());
        const auto report =
            HyprShelld::Components::parsePackageInspectionReport(
                QByteArrayView(inspection.at(1).toByteArray())
            );
        QVERIFY(report);
        QCOMPARE(report.value->archiveSha256, sha256(archiveBytes));

        auto installCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("InstallInspectedPackage")
        );
        auto staleCatalogDigest = initialDigest;
        staleCatalogDigest[0] = staleCatalogDigest.at(0) == QLatin1Char('0')
            ? QLatin1Char('1') : QLatin1Char('0');
        installCall.setArguments({
            token,
            report.value->archiveSha256,
            staleCatalogDigest,
        });
        auto staleInstallReply = client.call(installCall);
        QCOMPARE(staleInstallReply.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            staleInstallReply.errorName(),
            QStringLiteral(
                "org.hyprshelld.ComponentManager1.Error.StaleCatalogDigest"
            )
        );

        // The stale generation is checked before consuming the sender-bound
        // inspection, so the exact reviewed token remains usable against its
        // original generation.
        installCall.setArguments({
            token,
            report.value->archiveSha256,
            initialDigest,
        });
        const auto installReply = client.call(installCall);
        QCOMPARE(installReply.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(installReply.arguments().size(), 3);
        QCOMPARE(installReply.arguments().at(0).toString(), userComponentId);
        const auto packageDigest = installReply.arguments().at(1).toString();
        const auto installedCatalogDigest =
            installReply.arguments().at(2).toString();
        QCOMPARE(packageDigest, report.value->packageDigest);
        QVERIFY(installedCatalogDigest != initialDigest);

        auto runtimeCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("GetDeclarativeRuntime")
        );
        runtimeCall.setArguments({
            userComponentId,
            QString(64, QLatin1Char('0')),
            installedCatalogDigest,
        });
        auto runtimeReply = client.call(runtimeCall);
        QCOMPARE(runtimeReply.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(
            runtimeReply.errorName(),
            QStringLiteral(
                "org.hyprshelld.ComponentManager1.Error.PackageDigestMismatch"
            )
        );
        runtimeCall.setArguments({
            userComponentId,
            packageDigest,
            installedCatalogDigest,
        });
        runtimeReply = client.call(runtimeCall);
        QCOMPARE(runtimeReply.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(runtimeReply.arguments().size(), 1);
        QCOMPARE(
            runtimeReply.arguments().constFirst().toByteArray(),
            report.value->declarativeRuntime
        );

        QTRY_COMPARE_WITH_TIMEOUT(propertySpy.size(), 1, 3000);
        auto change = propertySpy.takeFirst();
        QCOMPARE(change.at(0).toString(), QString::fromLatin1(interfaceName));
        QCOMPARE(change.at(2).toStringList(), QStringList());
        auto changed = change.at(1).toMap();
        QCOMPARE(changed.size(), 1);
        QCOMPARE(
            changed.value(QStringLiteral("CatalogDigest")).toString(),
            installedCatalogDigest
        );

        auto removeCall = QDBusMessage::createMethodCall(
            QString::fromLatin1(busName),
            QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName),
            QStringLiteral("RemovePackage")
        );
        removeCall.setArguments({
            userComponentId,
            packageDigest,
            installedCatalogDigest,
        });
        const auto blocked = storageRoot + QStringLiteral("/block-reset");
        QVERIFY(writeInspectionFile(blocked, {}));
        QCOMPARE(client.call(removeCall).type(), QDBusMessage::ErrorMessage);
        QVERIFY(QFile::remove(blocked));
        const auto removeReply = client.call(removeCall);
        QCOMPARE(removeReply.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(removeReply.arguments().size(), 1);
        const auto removedCatalogDigest =
            removeReply.arguments().constFirst().toString();
        QCOMPARE(removedCatalogDigest, initialDigest);

        QTRY_COMPARE_WITH_TIMEOUT(propertySpy.size(), 1, 3000);
        change = propertySpy.takeFirst();
        QCOMPARE(change.at(0).toString(), QString::fromLatin1(interfaceName));
        QCOMPARE(change.at(2).toStringList(), QStringList());
        changed = change.at(1).toMap();
        QCOMPARE(changed.size(), 1);
        QCOMPARE(
            changed.value(QStringLiteral("CatalogDigest")).toString(),
            removedCatalogDigest
        );

        QDBusConnection::disconnectFromBus(watcherConnectionName);
    }

    void folderDiscoveryReviewAndRemoval()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto catalog = root.filePath(QStringLiteral("catalog"));
        const auto store = root.filePath(QStringLiteral("store"));
        QString error;
        QVERIFY2(HyprShelld::Tests::createValidCatalog(catalog, sourceComponentDirectory, error),
                 qPrintable(error));
        QVERIFY2(startUserService(catalog, store, error), qPrintable(error));
        auto client = QDBusConnection::sessionBus();
        const auto call = [&client](const QString &method, const QVariantList &arguments = {}) {
            auto request = QDBusMessage::createMethodCall(QString::fromLatin1(busName),
                QString::fromLatin1(objectPath), QString::fromLatin1(interfaceName), method);
            request.setArguments(arguments);
            return client.call(request);
        };
        const auto clearCount = [&client] {
            const auto request = QDBusMessage::createMethodCall(QStringLiteral("org.hyprshelld.Config1"),
                QStringLiteral("/org/hyprshelld/Config1/Components"),
                QStringLiteral("org.hyprshelld.ComponentConfig1"), QStringLiteral("ClearCount"));
            return client.call(request).arguments().value(0).toInt();
        };
        auto refresh = [&](bool hidden = false) {
            const auto reply = call(QStringLiteral("RefreshPluginFolders"), {hidden});
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1) {
                QTest::qFail(qPrintable(reply.errorMessage()), __FILE__, __LINE__);
                return QJsonObject{};
            }
            return QJsonDocument::fromJson(reply.arguments().first().toByteArray()).object();
        };
        const auto initial = refresh();
        const auto inbox = initial.value(QStringLiteral("path")).toString();
        QCOMPARE(inbox, store + QStringLiteral("/xdg-data/hyprshelld/plugins"));
        QVERIFY(QFileInfo(inbox).isDir());
        const auto folder = QStringLiteral("sample");
        const auto source = QDir(inbox).filePath(folder);
        const auto duplicate = QDir(inbox).filePath(QStringLiteral("copy"));
        QVERIFY(writeFolderFixture(source));
        QVERIFY(writeFolderFixture(duplicate));
        const auto rows = [&] { return refresh().value(QStringLiteral("folders")).toArray(); };
        auto results = rows();
        QCOMPARE(results.size(), 2);
        for (const auto &item : results) {
            QCOMPARE(item.toObject().value(QStringLiteral("state")).toString(), QStringLiteral("conflict"));
        }
        const auto protectedId = QString::fromLatin1(HyprShelld::Components::workspaceSwitcherId);
        QVERIFY(writeFolderFixture(duplicate, QStringLiteral("Reserved"), QStringLiteral("1.0.0"), protectedId));
        results = rows();
        QCOMPARE(results.size(), 2);
        QCOMPARE(results.first().toObject().value(QStringLiteral("state")).toString(), QStringLiteral("conflict"));
        QVERIFY(results.first().toObject().value(QStringLiteral("detail")).toString().contains(QStringLiteral("reserved")));
        QCOMPARE(results.last().toObject().value(QStringLiteral("state")).toString(), QStringLiteral("available"));
        QVERIFY(QDir(duplicate).removeRecursively());
        results = rows();
        QCOMPARE(results.size(), 1);
        const auto first = results.first().toObject();
        QCOMPARE(first.value(QStringLiteral("state")).toString(), QStringLiteral("available"));
        QCOMPARE(first.value(QStringLiteral("componentId")).toString(), userComponentId);
        const auto packageDigest = first.value(QStringLiteral("packageDigest")).toString();
        const auto catalogBefore = call(QStringLiteral("ListComponents")).arguments();
        QVERIFY(!catalogBefore.first().toStringList().contains(userComponentId));
        QCOMPARE(clearCount(), 0);
        QVERIFY(writeFolderFixture(source, QStringLiteral("Changed after discovery")));
        QCOMPARE(call(QStringLiteral("BeginPluginFolderInspection"), {folder, packageDigest}).errorName(),
                 QStringLiteral("org.hyprshelld.ComponentManager1.Error.StaleFolder"));

        QVERIFY(writeFolderFixture(source));
        DbusSignalWatcher watcher;
        QVERIFY(client.connect(QString::fromLatin1(busName), QString::fromLatin1(objectPath),
            QString::fromLatin1(interfaceName), QStringLiteral("PackageInspectionFinished"),
            &watcher, SLOT(packageInspectionFinished(QString,QByteArray,QString,QString))));
        QSignalSpy inspected(&watcher, &DbusSignalWatcher::inspectionObserved);
        const auto begin = call(QStringLiteral("BeginPluginFolderInspection"), {folder, packageDigest});
        QCOMPARE(begin.type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE_WITH_TIMEOUT(inspected.size(), 1, 3000);
        const auto review = HyprShelld::Components::parsePackageInspectionReport(
            QByteArrayView(inspected.first().at(1).toByteArray()));
        QVERIFY(review);
        QCOMPARE(review.value->packageDigest, packageDigest);
        QVERIFY(writeFolderFixture(source, QStringLiteral("Changed after review")));
        const auto installed = call(QStringLiteral("InstallInspectedPackage"),
            {begin.arguments().first(), review.value->archiveSha256, catalogBefore.at(1)});
        QCOMPARE(installed.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(clearCount(), 1);
        QCOMPARE(installed.arguments().at(1).toString(), packageDigest);
        const auto installedCatalog = installed.arguments().at(2);
        results = rows();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().toObject().value(QStringLiteral("state")).toString(), QStringLiteral("conflict"));
        QVERIFY(writeFolderFixture(source, QStringLiteral("Changed after review"), QStringLiteral("1.1.0")));
        results = rows();
        QCOMPARE(results.size(), 1);
        const auto visibleWhileShowingHidden = refresh(true).value(QStringLiteral("folders")).toArray();
        const auto update = visibleWhileShowingHidden.first().toObject();
        QCOMPARE(update.value(QStringLiteral("state")).toString(), QStringLiteral("update"));
        QCOMPARE(call(QStringLiteral("DismissPluginFolder"),
            {folder, update.value(QStringLiteral("packageDigest")).toString()}).type(), QDBusMessage::ReplyMessage);
        const auto reviewAgain = call(QStringLiteral("BeginPluginFolderInspection"),
            {folder, update.value(QStringLiteral("packageDigest")).toString()});
        QCOMPARE(reviewAgain.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(call(QStringLiteral("CancelPackageInspection"), {reviewAgain.arguments().first()}).type(),
                 QDBusMessage::ReplyMessage);
        QVERIFY(rows().isEmpty());
        QCOMPARE(call(QStringLiteral("ListComponents")).arguments().at(1), installedCatalog);

        QVERIFY(writeFolderFixture(source));
        results = rows();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().toObject().value(QStringLiteral("state")).toString(), QStringLiteral("installed"));
        QCOMPARE(call(QStringLiteral("RemovePackage"), {userComponentId, packageDigest, installedCatalog}).type(),
                 QDBusMessage::ReplyMessage);
        QVERIFY(rows().isEmpty());
        stopService();
        QVERIFY2(startUserService(catalog, store, error), qPrintable(error));
        QVERIFY(rows().isEmpty());
        QVERIFY(QFileInfo(source + QStringLiteral("/manifest.json")).isFile());
        QCOMPARE(call(QStringLiteral("BeginPluginFolderInspection"), {folder, packageDigest}).type(),
                 QDBusMessage::ErrorMessage);
        const auto hidden = refresh(true);
        QCOMPARE(hidden.value(QStringLiteral("hiddenCount")).toInt(), 1);
        const auto hiddenRows = hidden.value(QStringLiteral("folders")).toArray();
        QCOMPARE(hiddenRows.size(), 1);
        QCOMPARE(hiddenRows.first().toObject().value(QStringLiteral("state")).toString(), QStringLiteral("hidden"));
        const auto restore = call(QStringLiteral("BeginPluginFolderInspection"), {folder, packageDigest});
        QCOMPARE(restore.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(call(QStringLiteral("CancelPackageInspection"), {restore.arguments().first()}).type(),
                 QDBusMessage::ReplyMessage);
        QVERIFY(rows().isEmpty());
        QVERIFY(writeFolderFixture(source, QStringLiteral("New version")));
        results = rows();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().toObject().value(QStringLiteral("state")).toString(), QStringLiteral("available"));

        QVERIFY(writeFolderFixture(source));
        QCOMPARE(refresh(true).value(QStringLiteral("hiddenCount")).toInt(), 1);
        inspected.clear();
        const auto restoreAgain = call(QStringLiteral("BeginPluginFolderInspection"), {folder, packageDigest});
        QCOMPARE(restoreAgain.type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY_WITH_TIMEOUT(!inspected.isEmpty() && inspected.last().first() == restoreAgain.arguments().first(), 3000);
        const auto restored = call(QStringLiteral("InstallInspectedPackage"),
            {restoreAgain.arguments().first(), review.value->archiveSha256, catalogBefore.at(1)});
        QCOMPARE(restored.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(clearCount(), 1);
        results = rows();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().toObject().value(QStringLiteral("state")).toString(), QStringLiteral("installed"));
    }

    void invalidCatalogExitsWithoutClaimingBus()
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
        const auto manifestPath = HyprShelld::Tests::componentDirectory(
                                      root.path()
                                  )
            + QStringLiteral("/manifest.json");
        QVERIFY2(
            HyprShelld::Tests::replaceFile(
                manifestPath,
                QByteArrayLiteral("{not-json"),
                error
            ),
            qPrintable(error)
        );

        service_.setProgram(QCoreApplication::applicationFilePath());
        service_.setArguments({QStringLiteral("--serve"), root.path()});
        service_.start();
        QVERIFY(service_.waitForStarted(3000));
        QVERIFY(service_.waitForFinished(3000));
        QCOMPARE(service_.exitStatus(), QProcess::NormalExit);
        QVERIFY(service_.exitCode() != EXIT_SUCCESS);
        QVERIFY(!isRegistered());
    }

private:
    bool startService(const QString &root, QString &error)
    {
        return startServiceProcess(
            {QStringLiteral("--serve"), root},
            error
        );
    }

    bool startUserService(
        const QString &root,
        const QString &storageRoot,
        QString &error
    )
    {
        return startServiceProcess(
            {QStringLiteral("--serve-user"), root, storageRoot},
            error
        );
    }

    bool startServiceProcess(const QStringList &arguments, QString &error)
    {
        service_.setProgram(QCoreApplication::applicationFilePath());
        service_.setArguments(arguments);
        service_.setProcessChannelMode(QProcess::MergedChannels);
        service_.start();
        if (!service_.waitForStarted(3000)) {
            error = service_.errorString();
            return false;
        }

        QElapsedTimer timeout;
        timeout.start();
        while (timeout.elapsed() < 3000) {
            if (isRegistered()) {
                return true;
            }
            if (service_.state() == QProcess::NotRunning) {
                error = QString::fromUtf8(service_.readAll());
                return false;
            }
            QTest::qWait(10);
        }

        error = QStringLiteral("ComponentManager1 did not claim its bus name");
        return false;
    }

    void stopService()
    {
        if (service_.state() == QProcess::NotRunning) {
            return;
        }
        service_.terminate();
        if (!service_.waitForFinished(2000)) {
            service_.kill();
            service_.waitForFinished(2000);
        }
    }

    QProcess service_;
};

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    if (application.arguments().size() == 3
        && application.arguments().at(1) == QStringLiteral("--serve")) {
        return serveCatalog(application.arguments().at(2));
    }
    if (application.arguments().size() == 4
        && application.arguments().at(1) == QStringLiteral("--serve-user")) {
        return serveUserCatalog(
            application.arguments().at(2),
            application.arguments().at(3)
        );
    }

    ComponentdDbusTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "componentd_dbus_test.moc"
