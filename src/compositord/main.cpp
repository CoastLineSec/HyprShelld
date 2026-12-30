#include "compositor1_adaptor.h"
#include "activation_backend.h"
#include "compositor_service.h"
#include "shared_visual_source.h"
#include "transaction.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDebug>
#include <QDir>
#include <QFile>

#include <cstdlib>
#include <memory>
#include <optional>
#include <utility>

#ifndef HYPRSHELLD_HYPRLAND_CATALOG_FILE
#error "HYPRSHELLD_HYPRLAND_CATALOG_FILE must name the protected scalar catalog"
#endif

#ifndef HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE
#error "HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE must name the protected action catalog"
#endif

#ifndef HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE
#error "HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE must name the protected config schema"
#endif

namespace {

constexpr auto compositorBusName = "org.hyprshelld.Compositor1";
constexpr auto compositorObjectPath = "/org/hyprshelld/Compositor1";

std::optional<QByteArray> readBounded(
    const QString &path,
    const qsizetype maximum,
    QString &error
)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Cannot open %1: %2")
                    .arg(path, file.errorString());
        return std::nullopt;
    }
    auto bytes = file.read(maximum + 1);
    if (file.error() != QFileDevice::NoError) {
        error = QStringLiteral("Cannot read %1: %2")
                    .arg(path, file.errorString());
        return std::nullopt;
    }
    if (bytes.size() > maximum || !file.atEnd()) {
        error = QStringLiteral("Protected contract %1 exceeds its size limit")
                    .arg(path);
        return std::nullopt;
    }
    return bytes;
}

QString firstError(const HyprShelld::Hyprland::ValidationErrors &errors)
{
    if (errors.isEmpty()) {
        return QStringLiteral("The protected compositor contract is invalid");
    }
    return QStringLiteral("%1: %2 (%3)")
        .arg(errors.first().path, errors.first().message, errors.first().code);
}

struct Contracts {
    HyprShelld::Hyprland::Catalog catalog;
    HyprShelld::Hyprland::ActionCatalog actions;
};

std::optional<Contracts> loadContracts(bool release057)
{
    QString error;
    const auto catalogBytes = readBounded(
        release057 ? QStringLiteral(HYPRSHELLD_HYPRLAND_CATALOG_FILE_057) : QStringLiteral(HYPRSHELLD_HYPRLAND_CATALOG_FILE),
        HyprShelld::Hyprland::maximumCatalogBytes,
        error
    );
    const auto actionCatalogBytes = readBounded(
        release057 ? QStringLiteral(HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE_057) : QStringLiteral(HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE),
        HyprShelld::Hyprland::maximumActionCatalogBytes,
        error
    );
    const auto configSchemaBytes = readBounded(
        release057 ? QStringLiteral(HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE_057) : QStringLiteral(HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE),
        HyprShelld::Hyprland::maximumActionSchemaBytes,
        error
    );
    if (!catalogBytes || !actionCatalogBytes || !configSchemaBytes) {
        qCritical().noquote() << error;
        return std::nullopt;
    }

    auto catalog = HyprShelld::Hyprland::parseCatalog(*catalogBytes);
    if (!catalog) {
        qCritical().noquote() << firstError(catalog.errors);
        return std::nullopt;
    }
    auto actionCatalog = HyprShelld::Hyprland::parseActionCatalog(
        *actionCatalogBytes,
        *configSchemaBytes
    );
    if (!actionCatalog) {
        qCritical().noquote() << firstError(actionCatalog.errors);
        return std::nullopt;
    }

    return Contracts{std::move(*catalog.value), std::move(*actionCatalog.value)};
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("hyprshelld-compositord"));
    QCoreApplication::setOrganizationName(QStringLiteral("CoastLineSec"));

    auto connection = QDBusConnection::sessionBus();
    if (!connection.isConnected()) {
        qCritical().noquote()
            << QStringLiteral("Cannot connect to the session bus: %1")
                   .arg(connection.lastError().message());
        return EXIT_FAILURE;
    }

    auto sharedVisualSource = std::make_unique<
        HyprShelld::Compositor::DbusSharedVisualSource
    >(connection);
    HyprShelld::Compositor::CompositorService service(
        nullptr,
        connection,
        nullptr,
        {},
        {},
        std::move(sharedVisualSource)
    );
    const Compositor1Adaptor adaptor(&service);

    if (!connection.registerObject(
            QString::fromLatin1(compositorObjectPath),
            &service,
            QDBusConnection::ExportAdaptors
        )) {
        qCritical().noquote()
            << QStringLiteral("Cannot register Compositor1 object: %1")
                   .arg(connection.lastError().message());
        return EXIT_FAILURE;
    }
    if (!connection.registerService(QString::fromLatin1(compositorBusName))) {
        qCritical().noquote()
            << QStringLiteral("Cannot register Compositor1 service: %1")
                   .arg(connection.lastError().message());
        return EXIT_FAILURE;
    }

    // Everything below this point is intentionally ordered after acquiring the
    // unique public name. The transaction constructor itself is side-effect
    // free; initializeAuthority() takes the lease and performs recovery.
    const auto legacy = loadContracts(false);
    const auto current = loadContracts(true);
    if (!legacy || !current) return EXIT_FAILURE;

    using namespace HyprShelld::Compositor;
    const auto paths = StorePaths::standard();
    service.startWithRecovery([&](const QSet<QString> &seen) {
        auto publisher = std::make_unique<AtomicEntrypointPublisher>(
            paths.stateRoot, paths.configRoot, paths.managedConfigRoot,
            paths.stableEntrypointPath(),
            QDir(paths.managedConfigRoot).filePath(QStringLiteral("entrypoint-ownership.json"))
        );
        auto runtime = std::make_unique<HyprlandIpcRuntime>(
            qEnvironmentVariable("XDG_RUNTIME_DIR"),
            qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE"),
            paths.stableEntrypointPath()
        );
        runtime->setVersionPolicy({.major = 0, .minor = 56, .minimumPatch = 0,
                                   .maximumPatch = std::nullopt});
        CatalogProbe probe;
        const auto release057 = runtime->catalogRelease057(1000, &probe);
        auto backend = std::make_unique<LiveActivationBackend>(
            std::move(publisher), std::move(runtime));
        if (!release057) {
            // Read-only inventory has its own authenticated probe. It must
            // still work if Hyprland returns before the next startup attempt.
            backend->setVersionPolicy({.major = 0, .minor = 56, .minimumPatch = 0,
                                       .maximumPatch = std::nullopt});
            return CompositorService::StartupAttempt{std::move(backend), {}, probe.contextIssue};
        }

        const auto &contracts = *release057 ? *current : *legacy;
        const auto &version = contracts.catalog.hyprland;
        backend->setVersionPolicy({
            .major = version.major,
            .minor = version.minor,
            .minimumPatch = version.minimumPatch,
            .maximumPatch = version.maximumPatch,
            .allowRelease057Probe = false,
        });
        std::optional<ConfigurationTransaction::ReleaseDiagnostic> diagnostic;
        if (!*release057)
            diagnostic.emplace(probe.version, current->catalog, current->actions);
        auto guarded = paths;
        guarded.previouslyPresent = seen;
        return CompositorService::StartupAttempt{
            std::move(backend),
            std::make_unique<ConfigurationTransaction>(
                guarded, contracts.catalog, contracts.actions, std::move(diagnostic))
        };
    }, {paths.configRoot, paths.managedConfigRoot, paths.stateRoot,
        paths.userCustomPath(), paths.desiredPath()},
       {paths.stableEntrypointPath(), paths.lastGoodPath(), paths.activationPath(),
        paths.pendingPath(), paths.generationsPath(),
        QDir(paths.managedConfigRoot).filePath(QStringLiteral("entrypoint-ownership.json"))});
    return application.exec();
}
