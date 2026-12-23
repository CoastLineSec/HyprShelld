#pragma once

#include "validation_result.h"

#include <QByteArrayView>
#include <QString>
#include <QStringList>
#include <QtTypes>

#include <optional>

namespace HyprShelld::Components {

inline constexpr auto builtinIdPrefix =
    "io.github.coastlinesec.hyprshelld.";
inline constexpr auto workspaceSwitcherId =
    "io.github.coastlinesec.hyprshelld.workspace-switcher";
inline constexpr auto workspaceSwitcherFactory = "workspace-switcher";
inline constexpr auto launcherComponentId =
    "io.github.coastlinesec.hyprshelld.launcher";
inline constexpr auto launcherComponentFactory = "launcher";
inline constexpr auto notificationsComponentId =
    "io.github.coastlinesec.hyprshelld.notifications";
inline constexpr auto notificationsComponentFactory = "notifications";
inline constexpr auto systemTrayComponentId =
    "io.github.coastlinesec.hyprshelld.system-tray";
inline constexpr auto systemTrayComponentFactory = "system-tray";
inline constexpr auto activeWindowComponentId = "io.github.coastlinesec.hyprshelld.active-window";
inline constexpr auto activeWindowComponentFactory = "active-window";
inline constexpr auto privacyIndicatorComponentId = "io.github.coastlinesec.hyprshelld.privacy-indicator";
inline constexpr auto privacyIndicatorComponentFactory = "privacy-indicator";
inline constexpr auto keyboardLayoutComponentId = "io.github.coastlinesec.hyprshelld.keyboard-layout";
inline constexpr auto keyboardLayoutComponentFactory = "keyboard-layout";
inline constexpr auto keepAwakeComponentId = "io.github.coastlinesec.hyprshelld.keep-awake";
inline constexpr auto keepAwakeComponentFactory = "keep-awake";
inline constexpr auto nightLightComponentId = "io.github.coastlinesec.hyprshelld.night-light";
inline constexpr auto nightLightComponentFactory = "night-light";
inline constexpr auto scratchPadComponentId = "io.github.coastlinesec.hyprshelld.scratch-pad";
inline constexpr auto scratchPadComponentFactory = "scratch-pad";
inline constexpr auto weatherComponentId = "io.github.coastlinesec.hyprshelld.weather";
inline constexpr auto weatherComponentFactory = "weather";
inline constexpr auto systemMonitorComponentId = "io.github.coastlinesec.hyprshelld.system-monitor";
inline constexpr auto systemMonitorComponentFactory = "system-monitor";
inline constexpr auto mediaComponentId = "io.github.coastlinesec.hyprshelld.media";
inline constexpr auto mediaComponentFactory = "media";
inline constexpr auto bluetoothComponentId = "io.github.coastlinesec.hyprshelld.bluetooth";
inline constexpr auto bluetoothComponentFactory = "bluetooth";
inline constexpr auto powerComponentId = "io.github.coastlinesec.hyprshelld.power";
inline constexpr auto powerComponentFactory = "power";
inline constexpr auto networkComponentId =
    "io.github.coastlinesec.hyprshelld.network";
inline constexpr auto networkComponentFactory = "network";
inline constexpr auto audioComponentId =
    "io.github.coastlinesec.hyprshelld.audio";
inline constexpr auto audioComponentFactory = "audio";
inline constexpr auto microphoneComponentId =
    "io.github.coastlinesec.hyprshelld.microphone";
inline constexpr auto microphoneComponentFactory = "microphone";
inline constexpr auto timeComponentId =
    "io.github.coastlinesec.hyprshelld.time";
inline constexpr auto timeComponentFactory = "time";
inline constexpr auto calendardComponentId =
    "io.github.coastlinesec.hyprshelld.calendard";
inline constexpr auto calendardComponentEntrypoint = "hyprshelld-calendard";
inline constexpr auto contactsdComponentId =
    "io.github.coastlinesec.hyprshelld.contactsd";
inline constexpr auto contactsdComponentEntrypoint = "hyprshelld-contacts";
inline constexpr auto filesComponentId =
    "io.github.coastlinesec.hyprshelld.files";
inline constexpr auto filesComponentEntrypoint = "hyprshelld-files";
inline constexpr auto notepaddComponentId =
    "io.github.coastlinesec.hyprshelld.notepadd";
inline constexpr auto notepaddComponentEntrypoint = "hyprshelld-notepadd";
inline constexpr auto weatherdComponentId =
    "io.github.coastlinesec.hyprshelld.weatherd";
inline constexpr auto weatherdComponentEntrypoint = "hyprshelld-weather";
inline constexpr auto clockdComponentId =
    "io.github.coastlinesec.hyprshelld.clockd";
inline constexpr auto clockdComponentEntrypoint = "hyprshelld-clock";
inline constexpr auto calculatordComponentId =
    "io.github.coastlinesec.hyprshelld.calculatord";
inline constexpr auto calculatordComponentEntrypoint = "hyprshelld-calculatord";
inline constexpr auto emaildComponentId =
    "io.github.coastlinesec.hyprshelld.emaild";
inline constexpr auto emaildComponentEntrypoint = "hyprshelld-email";
inline constexpr auto currentComponentApiVersion = "1.0";
inline constexpr auto workspacesReadCapability = "shell.workspaces.read";
inline constexpr auto workspacesActivateCapability =
    "shell.workspaces.activate";
inline constexpr auto launcherOpenCapability = "shell.launcher.open";

[[nodiscard]] bool isAudioWidget(QStringView componentId);
[[nodiscard]] QLatin1StringView statusWidgetFactory(QStringView componentId);

enum class ComponentOrigin {
    System,
    User,
};

enum class ComponentType {
    BarWidget,
    DesktopWidget,
    ShellApplication,
    ShellService,
};

inline constexpr auto approximateLocationCapability = "location.approximate";

enum class RuntimeKind {
    BuiltinV1,
    DeclarativeV1,
    DeclarativeAreaV1,
    QmlFullTrustV1,
    ProcessV1,
    DeclarativeConverterV1,
};

[[nodiscard]] constexpr bool isDeclarativeRuntime(RuntimeKind kind)
{
    return kind == RuntimeKind::DeclarativeV1 || kind == RuntimeKind::DeclarativeAreaV1
        || kind == RuntimeKind::DeclarativeConverterV1;
}
[[nodiscard]] bool isDeclarativeRuntime(QStringView kind);

struct ComponentAuthor final {
    QString name;
    std::optional<QString> email;
    std::optional<QString> homepage;

    friend bool operator==(
        const ComponentAuthor &,
        const ComponentAuthor &
    ) = default;
};

struct CapabilityRequest final {
    QString id;
    QString reason;

    friend bool operator==(
        const CapabilityRequest &,
        const CapabilityRequest &
    ) = default;
};

struct ComponentDependency final {
    QString id;
    QString versionRequirement;

    friend bool operator==(
        const ComponentDependency &,
        const ComponentDependency &
    ) = default;
};

struct ComponentRuntime final {
    RuntimeKind kind = RuntimeKind::BuiltinV1;
    QString factory;
    QString entrypoint;
    QStringList arguments;

    friend bool operator==(
        const ComponentRuntime &,
        const ComponentRuntime &
    ) = default;
};

struct ComponentManifest final {
    quint32 manifestVersion = 1;
    ComponentOrigin origin = ComponentOrigin::User;
    QString id;
    QString version;
    ComponentType type = ComponentType::BarWidget;
    QString name;
    QString description;
    QVector<ComponentAuthor> authors;
    QString license;
    std::optional<QString> homepage;
    std::optional<QString> source;
    std::optional<QString> issues;
    QString componentApiVersion;
    ComponentRuntime runtime;
    std::optional<QString> settingsSchema;
    QVector<CapabilityRequest> requestedCapabilities;
    QVector<ComponentDependency> dependencies;

    friend bool operator==(
        const ComponentManifest &,
        const ComponentManifest &
    ) = default;
};

[[nodiscard]] QString toString(ComponentOrigin origin);
[[nodiscard]] QString toString(ComponentType type);
[[nodiscard]] QString toString(RuntimeKind kind);

[[nodiscard]] std::optional<ComponentType> componentTypeFromString(
    const QString &value
);
[[nodiscard]] std::optional<RuntimeKind> runtimeKindFromString(
    const QString &value
);

[[nodiscard]] bool isValidComponentId(const QString &id);
[[nodiscard]] bool isValidCapabilityId(const QString &id);
[[nodiscard]] bool isReservedBuiltinId(const QString &id);
[[nodiscard]] bool isStrictSemanticVersion(const QString &version);

[[nodiscard]] ValidationResult<ComponentManifest> parseComponentManifest(
    QByteArrayView bytes,
    ComponentOrigin origin
);

// The current host supports its exact protected built-in factories and the
// fixed native first-party application entrypoints and the data-only declarative
// bar runtime. Structural parsing
// remains separate so reserved executable runtimes do not become usable by
// implication.
[[nodiscard]] ValidationErrors validateCurrentHostSupport(
    const ComponentManifest &manifest
);

} // namespace HyprShelld::Components
