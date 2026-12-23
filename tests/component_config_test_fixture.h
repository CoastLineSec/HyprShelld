#pragma once

#include "component/component_configuration.h"
#include "component/component_contract.h"
#include "component/component_package_bundle.h"
#include "component/settings_schema.h"
#include "component_store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

namespace HyprShelld::Tests {

inline QByteArray readBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

inline bool writeBytes(const QString &path, const QByteArray &bytes)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(bytes) == bytes.size();
}

inline ComponentPaths componentPathsFor(
    const QString &root,
    const QString &defaultsFile
)
{
    return {
        .activeFile = root + QStringLiteral("/config/hyprshelld/components.json"),
        .recoveryFile = root
            + QStringLiteral("/state/hyprshelld/components.last-good.json"),
        .defaultsFile = defaultsFile,
    };
}

inline Components::ConfigurationCatalog configurationCatalog(
    const QString &defaultsFile,
    const QString &schemaFile
)
{
    const auto root = QJsonDocument::fromJson(readBytes(defaultsFile)).object();
    const auto desired = root.value(QStringLiteral("components"))
                             .toObject();
    const auto parsedSchema = Components::parseSettingsSchema(
        QByteArrayView(readBytes(schemaFile))
    );
    Q_ASSERT(parsedSchema);
    const auto timeSchemaPath = QDir(QFileInfo(schemaFile).absolutePath())
        .filePath(QStringLiteral("../io.github.coastlinesec.hyprshelld.time/settings.schema.json"));
    const auto timeSchema = Components::parseSettingsSchema(
        QByteArrayView(readBytes(timeSchemaPath))
    );
    Q_ASSERT(timeSchema);
    Components::ConfigurationCatalog catalog;
    catalog.digest = QString(64, QLatin1Char('a'));
    for (const auto *application : {Components::calendardComponentId, Components::emaildComponentId,
                                    Components::contactsdComponentId, Components::filesComponentId,
                                    Components::notepaddComponentId,
                                    Components::weatherdComponentId, Components::clockdComponentId,
                                    Components::calculatordComponentId}) {
        const auto id = QString::fromLatin1(application);
        const auto path = QDir(QFileInfo(schemaFile).absolutePath())
            .filePath(QStringLiteral("../%1/settings.schema.json").arg(id));
        const auto schema = Components::parseSettingsSchema(QByteArrayView(readBytes(path)));
        Q_ASSERT(schema);
        catalog.entries.insert(id, {
            .packageDigest = desired.value(id).toObject().value(QStringLiteral("packageDigest")).toString(),
            .type = Components::ComponentType::ShellApplication,
            .origin = Components::ComponentOrigin::System,
            .settingsSchema = *schema.value,
            .componentApiVersion = QString::fromLatin1(Components::currentComponentApiVersion),
            .runtimeKind = Components::RuntimeKind::ProcessV1,
            .activationSupported = true,
        });
    }
    catalog.entries.insert(QString::fromLatin1(Components::notificationsComponentId), {
        .packageDigest = desired.value(QString::fromLatin1(Components::notificationsComponentId))
            .toObject().value(QStringLiteral("packageDigest")).toString(),
        .type = Components::ComponentType::BarWidget,
        .origin = Components::ComponentOrigin::System,
    });
    const auto tray = QString::fromLatin1(Components::systemTrayComponentId);
    catalog.entries.insert(tray, {
        .packageDigest = desired.value(tray).toObject().value(QStringLiteral("packageDigest")).toString(),
        .type = Components::ComponentType::BarWidget,
        .origin = Components::ComponentOrigin::System,
        .componentApiVersion = QString::fromLatin1(Components::currentComponentApiVersion),
        .activationSupported = true,
    });
    for (const auto *widget : {Components::audioComponentId, Components::microphoneComponentId,
                               Components::networkComponentId, Components::powerComponentId,
                               Components::bluetoothComponentId, Components::mediaComponentId,
                               Components::activeWindowComponentId, Components::keyboardLayoutComponentId,
                               Components::keepAwakeComponentId,
                               Components::nightLightComponentId,
                               Components::scratchPadComponentId,
                               Components::privacyIndicatorComponentId,
                               Components::weatherComponentId,
                               Components::systemMonitorComponentId}) {
        const auto id = QString::fromLatin1(widget);
        const auto path = QDir(QFileInfo(schemaFile).absolutePath())
            .filePath(QStringLiteral("../%1/settings.schema.json").arg(id));
        const auto schema = Components::parseSettingsSchema(QByteArrayView(readBytes(path)));
        Q_ASSERT(schema);
        catalog.entries.insert(id, {
            // Opt-in widgets have no digest in the default user layout.
            .packageDigest = desired.contains(id)
                ? desired.value(id).toObject().value(QStringLiteral("packageDigest")).toString()
                : Components::deriveComponentPackageDigest({
                    {QStringLiteral("manifest.json"), readBytes(QFileInfo(path).dir().filePath(QStringLiteral("manifest.json")))},
                    {QStringLiteral("settings.schema.json"), readBytes(path)},
                }),
            .type = Components::ComponentType::BarWidget,
            .origin = Components::ComponentOrigin::System,
            .settingsSchema = *schema.value,
            .componentApiVersion = QString::fromLatin1(Components::currentComponentApiVersion),
            .activationSupported = true,
        });
    }
    catalog.entries.insert(QString::fromLatin1(Components::timeComponentId), {
        .packageDigest = desired.value(QString::fromLatin1(Components::timeComponentId))
            .toObject().value(QStringLiteral("packageDigest")).toString(),
        .type = Components::ComponentType::BarWidget,
        .origin = Components::ComponentOrigin::System,
        .settingsSchema = *timeSchema.value,
    });
    catalog.entries.insert(
        QString::fromLatin1(Components::workspaceSwitcherId),
        {
            .packageDigest = desired.value(QString::fromLatin1(
                Components::workspaceSwitcherId
            )).toObject().value(
                QStringLiteral("packageDigest")
            ).toString(),
            .type = Components::ComponentType::BarWidget,
            .origin = Components::ComponentOrigin::System,
            .settingsSchema = *parsedSchema.value,
            .requestedCapabilities = {
                QString::fromLatin1(Components::workspacesActivateCapability),
                QString::fromLatin1(Components::workspacesReadCapability),
            },
        }
    );
    catalog.entries.insert(
        QString::fromLatin1(Components::launcherComponentId),
        {
            .packageDigest = desired.value(QString::fromLatin1(
                Components::launcherComponentId
            )).toObject().value(
                QStringLiteral("packageDigest")
            ).toString(),
            .type = Components::ComponentType::BarWidget,
            .origin = Components::ComponentOrigin::System,
            .settingsSchema = {},
            .requestedCapabilities = {
                QString::fromLatin1(Components::launcherOpenCapability),
            },
        }
    );
    return catalog;
}

} // namespace HyprShelld::Tests
