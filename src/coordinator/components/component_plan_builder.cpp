#include "component_plan_builder.h"

#include "component/builtin_component_defaults.h"
#include "component/component_contract.h"
#include "component/declarative_document.h"

#include <QRegularExpression>
#include <QSet>

#include <array>
#include <utility>

namespace HyprShelld::Components {
namespace {

const QRegularExpression &digestPattern()
{
    static const QRegularExpression pattern(
        QStringLiteral("^[0-9a-f]{64}$")
    );
    return pattern;
}

void appendError(
    ValidationErrors &errors,
    QString path,
    QString code,
    QString message
)
{
    errors.append({
        .path = std::move(path),
        .code = std::move(code),
        .message = std::move(message),
    });
}

bool isExactWorkspaceCatalogEntry(const RuntimeCatalogEntry &entry)
{
    auto capabilities = entry.capabilityIds;
    capabilities.sort();
    return entry.componentId == QLatin1StringView(workspaceSwitcherId)
        && entry.componentType == QStringLiteral("bar-widget")
        && digestPattern().match(entry.packageDigest).hasMatch()
        && entry.origin == QStringLiteral("system")
        && !entry.removable
        && entry.componentApiVersion
            == QLatin1StringView(currentComponentApiVersion)
        && entry.runtimeKind == QStringLiteral("builtin-v1")
        && entry.factory == QLatin1StringView(workspaceSwitcherFactory)
        && entry.runtimeEntryPoint.isEmpty()
        && entry.runtimeArguments.isEmpty()
        && entry.dependencyIds.isEmpty()
        && capabilities
            == QStringList{
                QString::fromLatin1(workspacesActivateCapability),
                QString::fromLatin1(workspacesReadCapability),
            };
}

bool isExactLauncherCatalogEntry(const RuntimeCatalogEntry &entry)
{
    return entry.componentId == QLatin1StringView(launcherComponentId)
        && entry.componentType == QStringLiteral("bar-widget")
        && digestPattern().match(entry.packageDigest).hasMatch()
        && entry.origin == QStringLiteral("system")
        && !entry.removable
        && entry.componentApiVersion
            == QLatin1StringView(currentComponentApiVersion)
        && entry.runtimeKind == QStringLiteral("builtin-v1")
        && entry.factory == QLatin1StringView(launcherComponentFactory)
        && entry.runtimeEntryPoint.isEmpty()
        && entry.runtimeArguments.isEmpty()
        && entry.dependencyIds.isEmpty()
        && entry.capabilityIds
            == QStringList{QString::fromLatin1(launcherOpenCapability)};
}

bool isExactDeclarativeCatalogEntry(const RuntimeCatalogEntry &entry)
{
    return entry.componentType == QStringLiteral("bar-widget")
        && digestPattern().match(entry.packageDigest).hasMatch()
        && entry.origin == QStringLiteral("user")
        && entry.removable
        && entry.componentApiVersion
            == QLatin1StringView(currentComponentApiVersion)
        && entry.runtimeKind == QStringLiteral("declarative-v1")
        && entry.factory.isEmpty()
        && !entry.runtimeEntryPoint.isEmpty()
        && entry.runtimeArguments.isEmpty()
        && entry.capabilityIds.isEmpty()
        && entry.dependencyIds.isEmpty()
        && !entry.declarativeRuntime.isEmpty()
        && entry.declarativeDocument.has_value()
        && serializeDeclarativeDocument(*entry.declarativeDocument)
            == entry.declarativeRuntime;
}

bool isStatelessBuiltinEntry(const RuntimeCatalogEntry &entry,
                             QLatin1StringView componentId, QLatin1StringView factory)
{
    return entry.componentId == componentId
        && entry.componentType == QStringLiteral("bar-widget")
        && digestPattern().match(entry.packageDigest).hasMatch()
        && entry.origin == QStringLiteral("system")
        && !entry.removable
        && entry.componentApiVersion
            == QLatin1StringView(currentComponentApiVersion)
        && entry.runtimeKind == QStringLiteral("builtin-v1")
        && entry.factory == factory
        && entry.runtimeEntryPoint.isEmpty()
        && entry.runtimeArguments.isEmpty()
        && entry.dependencyIds.isEmpty()
        && entry.capabilityIds.isEmpty();
}

std::optional<QString> resolveDeclarativeText(
    const RuntimeCatalogEntry &entry,
    const RuntimeDesiredComponent &component
)
{
    if (!entry.declarativeDocument.has_value()) {
        return std::nullopt;
    }
    const auto &source = entry.declarativeDocument->text;
    QString text;
    if (source.kind == DeclarativeTextSourceKind::Literal) {
        text = source.value;
    } else {
        const auto value = component.settings.value(source.value);
        if (!value.isString()) {
            return std::nullopt;
        }
        text = value.toString();
    }
    if (!isValidDeclarativeResolvedText(text)) {
        return std::nullopt;
    }
    return text;
}

QStringList *regionByName(SurfaceBarLayout &layout, const QString &name)
{
    if (name == QStringLiteral("start")) {
        return &layout.start;
    }
    if (name == QStringLiteral("center")) {
        return &layout.center;
    }
    return &layout.end;
}

const QStringList *desiredRegionByName(
    const RuntimeDesiredBarLayout &layout,
    const QString &name
)
{
    if (name == QStringLiteral("start")) {
        return &layout.start;
    }
    if (name == QStringLiteral("center")) {
        return &layout.center;
    }
    return &layout.end;
}

} // namespace

ValidationResult<SurfacePlan> buildSurfacePlan(
    const RuntimeCatalogSnapshot &catalog,
    const RuntimeConfigurationSnapshot &configuration
)
{
    ValidationResult<SurfacePlan> result;
    if (!digestPattern().match(catalog.catalogDigest).hasMatch()) {
        appendError(
            result.errors,
            QStringLiteral("$.catalogDigest"),
            QStringLiteral("component-runtime.invalid-catalog-digest"),
            QStringLiteral("The catalog digest is invalid.")
        );
        return result;
    }
    if (configuration.catalogDigest != catalog.catalogDigest) {
        appendError(
            result.errors,
            QStringLiteral("$.catalogDigest"),
            QStringLiteral("component-runtime.catalog-mismatch"),
            QStringLiteral("The component configuration was validated against another catalog.")
        );
        return result;
    }

    QSet<QString> listedIds;
    for (qsizetype index = 0; index < catalog.listedComponentIds.size(); ++index) {
        const auto &componentId = catalog.listedComponentIds.at(index);
        if (!isValidComponentId(componentId)
            || listedIds.contains(componentId)) {
            appendError(
                result.errors,
                QStringLiteral("$.catalog.componentIds[%1]").arg(index),
                QStringLiteral("component-runtime.invalid-catalog-id-set"),
                QStringLiteral("The catalog ID set contains an invalid or duplicate ID.")
            );
            return result;
        }
        listedIds.insert(componentId);
    }
    if (listedIds.size() != catalog.entries.size()) {
        appendError(
            result.errors,
            QStringLiteral("$.catalog"),
            QStringLiteral("component-runtime.incomplete-catalog"),
            QStringLiteral("The hydrated catalog entries do not match the listed ID set.")
        );
        return result;
    }
    for (auto iterator = catalog.entries.cbegin(); iterator != catalog.entries.cend(); ++iterator) {
        if (!listedIds.contains(iterator.key())
            || iterator->componentId != iterator.key()) {
            appendError(
                result.errors,
                QStringLiteral("$.catalog.%1").arg(iterator.key()),
                QStringLiteral("component-runtime.incomplete-catalog"),
                QStringLiteral("A hydrated catalog entry does not match its listed ID.")
            );
            return result;
        }
    }

    const auto workspaceId = QString::fromLatin1(workspaceSwitcherId);
    const auto workspaceCatalog = catalog.entries.constFind(workspaceId);
    if (workspaceCatalog == catalog.entries.cend()
        || !isExactWorkspaceCatalogEntry(*workspaceCatalog)) {
        appendError(
            result.errors,
            QStringLiteral("$.catalog.%1").arg(workspaceId),
            QStringLiteral("component-runtime.invalid-builtin-factory"),
            QStringLiteral("The protected workspace factory declaration is missing or invalid.")
        );
        return result;
    }

    const auto launcherId = QString::fromLatin1(launcherComponentId);
    const auto launcherCatalog = catalog.entries.constFind(launcherId);
    if (launcherCatalog != catalog.entries.cend()
        && !isExactLauncherCatalogEntry(*launcherCatalog)) {
        appendError(
            result.errors,
            QStringLiteral("$.catalog.%1").arg(launcherId),
            QStringLiteral("component-runtime.invalid-builtin-factory"),
            QStringLiteral("The protected Launcher factory declaration is invalid.")
        );
        return result;
    }

    const auto timeId = QString::fromLatin1(timeComponentId);
    const auto notificationsId = QString::fromLatin1(notificationsComponentId);
    const auto systemTrayId = QString::fromLatin1(systemTrayComponentId);
    const auto audioId = QString::fromLatin1(audioComponentId);
    for (const auto &[id, factory] : {std::pair{QLatin1StringView(timeComponentId),
                                               QLatin1StringView(timeComponentFactory)},
                                     std::pair{QLatin1StringView(notificationsComponentId),
                                               QLatin1StringView(notificationsComponentFactory)},
                                     std::pair{QLatin1StringView(systemTrayComponentId),
                                               QLatin1StringView(systemTrayComponentFactory)},
                                     std::pair{QLatin1StringView(audioComponentId),
                                               QLatin1StringView(audioComponentFactory)}}) {
        const auto entry = catalog.entries.constFind(id.toString());
        if (entry != catalog.entries.cend() && !isStatelessBuiltinEntry(*entry, id, factory)) {
            appendError(result.errors, QStringLiteral("$.catalog.%1").arg(id),
                QStringLiteral("component-runtime.invalid-builtin-factory"),
                QStringLiteral("The protected %1 factory declaration is invalid.").arg(factory));
            return result;
        }
    }

    if (configuration.instances.size() > maximumSurfacePlanInstances
        || configuration.barLayouts.size() > maximumSurfacePlanBarLayouts) {
        appendError(
            result.errors,
            QStringLiteral("$"),
            QStringLiteral("component-runtime.plan-limit"),
            QStringLiteral("The desired visual configuration exceeds the runtime limits.")
        );
        return result;
    }

    SurfacePlan plan;
    plan.catalogDigest = catalog.catalogDigest;
    plan.configurationRevision = configuration.revision;

    QSet<QString> placed;
    auto layoutIds = configuration.barLayouts.keys();
    layoutIds.sort();
    for (const auto &layoutId : layoutIds) {
        const auto &desiredLayout = configuration.barLayouts.value(layoutId);
        if (desiredLayout.outputMode != QStringLiteral("all")) {
            appendError(
                result.errors,
                QStringLiteral("$.layouts.bars.%1.outputs.mode").arg(layoutId),
                QStringLiteral("component-runtime.unsupported-output-selector"),
                QStringLiteral("Only the all-output selector is supported.")
            );
            return result;
        }

        SurfaceBarLayout effectiveLayout;
        effectiveLayout.outputMode = desiredLayout.outputMode;
        const std::array<QString, 3> regionNames {
            QStringLiteral("start"),
            QStringLiteral("center"),
            QStringLiteral("end"),
        };

        for (const auto &regionName : regionNames) {
            const auto *desiredIds = desiredRegionByName(
                desiredLayout,
                regionName
            );
            auto *effectiveIds = regionByName(effectiveLayout, regionName);
            for (qsizetype index = 0; index < desiredIds->size(); ++index) {
                const auto &instanceId = desiredIds->at(index);
                const auto placementPath = QStringLiteral(
                    "$.layouts.bars.%1.regions.%2[%3]"
                ).arg(layoutId, regionName).arg(index);
                if (placed.contains(instanceId)) {
                    appendError(
                        result.errors,
                        placementPath,
                        QStringLiteral("component-runtime.duplicate-placement"),
                        QStringLiteral("A visual instance may be placed only once.")
                    );
                    return result;
                }
                placed.insert(instanceId);

                const auto desiredInstance = configuration.instances.constFind(
                    instanceId
                );
                if (desiredInstance == configuration.instances.cend()) {
                    appendError(
                        result.errors,
                        placementPath,
                        QStringLiteral("component-runtime.dangling-instance"),
                        QStringLiteral("The placement references an unknown instance.")
                    );
                    return result;
                }
                if (!desiredInstance->enabled) {
                    continue;
                }

                const auto desiredComponent = configuration.components.constFind(
                    desiredInstance->componentId
                );
                const auto catalogEntry = catalog.entries.constFind(
                    desiredInstance->componentId
                );
                if (desiredComponent == configuration.components.cend()
                    || catalogEntry == catalog.entries.cend()
                    || !desiredComponent->enabled
                    || desiredComponent->packageDigest
                        != catalogEntry->packageDigest) {
                    // Missing definitions and digest-mismatched desired records
                    // are deliberately inert rather than discarded.
                    continue;
                }

                const auto workspaceBuiltinValid =
                    desiredInstance->componentId == workspaceId
                    && isExactWorkspaceCatalogEntry(*catalogEntry)
                    && desiredComponent->grantedCapabilities.isEmpty()
                    && isValidWorkspaceSwitcherSettings(
                        desiredInstance->settings
                    );
                const auto launcherBuiltinValid =
                    desiredInstance->componentId == launcherId
                    && isExactLauncherCatalogEntry(*catalogEntry)
                    && desiredComponent->grantedCapabilities.isEmpty()
                    && desiredComponent->settings.isEmpty()
                    && desiredInstance->settings.isEmpty();
                const auto timeBuiltinValid =
                    desiredInstance->componentId == timeId
                    && desiredComponent->grantedCapabilities.isEmpty()
                    && desiredComponent->settings.isEmpty()
                    && isValidTimeSettings(desiredInstance->settings);
                const auto statelessBuiltinValid =
                    (desiredInstance->componentId == notificationsId
                        || desiredInstance->componentId == systemTrayId
                        || desiredInstance->componentId == audioId)
                    && desiredComponent->grantedCapabilities.isEmpty()
                    && desiredComponent->settings.isEmpty()
                    && desiredInstance->settings.isEmpty();
                const auto builtinValid = statelessBuiltinValid || workspaceBuiltinValid
                    || launcherBuiltinValid || timeBuiltinValid;
                const auto declarativeText = resolveDeclarativeText(
                    *catalogEntry,
                    *desiredComponent
                );
                const auto declarativeValid =
                    isExactDeclarativeCatalogEntry(*catalogEntry)
                    && layoutId == QLatin1StringView(defaultBarLayoutId)
                    && desiredComponent->grantedCapabilities.isEmpty()
                    && desiredInstance->settings.isEmpty()
                    && declarativeText.has_value();
                if (!builtinValid && !declarativeValid) {
                    appendError(
                        result.errors,
                        QStringLiteral("$.instances.%1").arg(instanceId),
                        QStringLiteral("component-runtime.invalid-effective-instance"),
                        QStringLiteral("The desired trusted instance is invalid.")
                    );
                    return result;
                }

                const auto &document = catalogEntry->declarativeDocument;
                plan.instances.insert(instanceId, {
                    .componentId = catalogEntry->componentId,
                    .componentType = catalogEntry->componentType,
                    .packageDigest = catalogEntry->packageDigest,
                    .runtimeKind = catalogEntry->runtimeKind,
                    .factory = catalogEntry->factory,
                    .declarativeText = declarativeValid
                        ? *declarativeText : QString(),
                    .declarativeTooltip = declarativeValid
                        && document->tooltip.has_value()
                            ? *document->tooltip : QString(),
                    .declarativeMaximumWidth = declarativeValid
                        ? document->maximumWidth.value_or(
                            defaultDeclarativeMaximumWidth
                        ) : 0,
                    .settings = builtinValid
                        ? desiredInstance->settings : QJsonObject(),
                });
                effectiveIds->append(instanceId);
            }
        }

        plan.barLayouts.insert(layoutId, std::move(effectiveLayout));
    }

    result.value = std::move(plan);
    return result;
}

} // namespace HyprShelld::Components
