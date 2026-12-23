pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import HyprShelld.Client
import HyprShelld.UI
import "../HyprlandWorkspaceProtocol.js" as Protocol

Item {
    id: root

    required property var activation
    required property string outputName
    required property var workspaceSource
    property var media: null
    property var bluetooth: null
    property var keyboardSource: null
    property var systemMonitor: null
    property var captureMonitor: null
    property var network: null
    property bool verticalBar: false
    property string barEdge: verticalBar ? "left" : "top"
    property bool interactive: true
    property bool keyboardNavigationEnabled: false
    property bool animationsEnabled: true

    signal launcherRequested(string outputName)
    signal timeSettingsRequested()
    signal panelRequested(Item trigger, int kind)
    property Item selectedTrigger

    readonly property var settings: root.activation
        ? (root.activation.settings || ({}))
        : ({})
    readonly property bool workspaceSettingsValid:
        root.validWorkspaceSettings(root.settings)
    readonly property bool launcherSettingsValid:
        root.hasExactKeys(root.settings, [])
    readonly property bool authorityValid: {
        if (!root.activation)
            return false;
        if (typeof root.activation.compiledFallback !== "boolean")
            return false;
        if (root.activation.compiledFallback === true)
            return String(root.activation.packageDigest || "").length === 0;
        return /^[0-9a-f]{64}$/.test(
            String(root.activation.packageDigest || "")
        );
    }
    readonly property bool workspaceFactorySupported:
        root.activation
        && String(root.activation.componentId || "")
            === "io.github.coastlinesec.hyprshelld.workspace-switcher"
        && String(root.activation.componentType || "") === "bar-widget"
        && String(root.activation.runtimeKind || "") === "builtin-v1"
        && String(root.activation.factory || "") === "workspace-switcher"
        && root.authorityValid
        && root.workspaceSettingsValid
    readonly property bool launcherFactorySupported:
        root.activation
        && String(root.activation.componentId || "")
            === "io.github.coastlinesec.hyprshelld.launcher"
        && String(root.activation.componentType || "") === "bar-widget"
        && String(root.activation.runtimeKind || "") === "builtin-v1"
        && String(root.activation.factory || "") === "launcher"
        && root.authorityValid
        && root.launcherSettingsValid
    readonly property bool audioFactorySupported: matchesDeviceWidget("audio")
    readonly property bool microphoneFactorySupported: matchesDeviceWidget("microphone")

    function matchesDeviceWidget(factory: string): bool {
        return !!root.activation && root.activation.componentId === "io.github.coastlinesec.hyprshelld." + factory
            && root.activation.factory === factory && root.activation.componentType === "bar-widget"
            && root.activation.runtimeKind === "builtin-v1" && root.activation.compiledFallback === false
            && root.authorityValid && AudioWidgetSettings.valid(root.settings)
    }
    readonly property bool bluetoothFactorySupported: matchesStatusWidget("bluetooth")
    readonly property bool activeWindowFactorySupported: matchesStatusWidget("active-window")
    readonly property bool mediaFactorySupported: matchesStatusWidget("media")
    readonly property bool powerFactorySupported: matchesStatusWidget("power")
    readonly property bool keepAwakeFactorySupported: matchesStatusWidget("keep-awake")
    readonly property bool nightLightFactorySupported: matchesStatusWidget("night-light")
    readonly property bool keyboardFactorySupported: matchesStatusWidget("keyboard-layout")
    readonly property bool scratchPadFactorySupported: matchesStatusWidget("scratch-pad")
    readonly property bool weatherFactorySupported: matchesStatusWidget("weather")
    readonly property bool privacyFactorySupported: matchesStatusWidget("privacy-indicator")
    readonly property bool systemMonitorFactorySupported: matchesStatusWidget("system-monitor")
    readonly property bool networkFactorySupported: matchesStatusWidget("network")
    readonly property bool trayFactorySupported: matchesStatusWidget("system-tray")
    readonly property bool notificationsFactorySupported: matchesStatusWidget("notifications")

    function matchesStatusWidget(factory: string): bool {
        return !!root.activation && root.activation.componentId === "io.github.coastlinesec.hyprshelld." + factory
            && root.activation.factory === factory && root.activation.componentType === "bar-widget"
            && root.activation.runtimeKind === "builtin-v1" && root.activation.compiledFallback === false
            && root.authorityValid && (factory === "network" ? NetworkWidgetSettings.valid(root.settings)
                : factory === "keep-awake" ? KeepAwakeWidgetSettings.valid(root.settings)
                : factory === "night-light" ? NightLightWidgetSettings.valid(root.settings)
                : factory === "keyboard-layout" ? KeyboardLayoutWidgetSettings.valid(root.settings)
                : factory === "scratch-pad" ? ScratchPadWidgetSettings.valid(root.settings)
                : factory === "weather" ? WeatherWidgetSettings.valid(root.settings)
                : factory === "privacy-indicator" ? PrivacyIndicatorWidgetSettings.valid(root.settings)
                : factory === "system-monitor" ? SystemMonitorWidgetSettings.valid(root.settings)
                : factory === "bluetooth" ? BluetoothWidgetSettings.valid(root.settings)
                : factory === "active-window" ? ActiveWindowWidgetSettings.valid(root.settings)
                : factory === "media" ? MediaWidgetSettings.valid(root.settings)
                : factory === "power" ? PowerWidgetSettings.valid(root.settings) : root.hasExactKeys(root.settings, []))
    }

    readonly property bool timeFactorySupported:
        root.activation
        && String(root.activation.componentId || "")
            === "io.github.coastlinesec.hyprshelld.time"
        && String(root.activation.componentType || "") === "bar-widget"
        && String(root.activation.runtimeKind || "") === "builtin-v1"
        && String(root.activation.factory || "") === "time"
        && root.authorityValid
        && TimeWidgetSettings.valid(root.activation.settings)

    function hasExactKeys(object, expectedKeys) {
        if (!object || typeof object !== "object" || Array.isArray(object))
            return false;
        const actual = Object.keys(object).sort();
        const expected = Array.from(expectedKeys).sort();
        if (actual.length !== expected.length)
            return false;
        for (let index = 0; index < expected.length; ++index) {
            if (actual[index] !== expected[index])
                return false;
        }
        return true;
    }

    function validWorkspaceSettings(settings) {
        if (!root.hasExactKeys(settings, [
                "showIdentifiers",
                "showNames",
                "showApplications",
                "maximumApplications",
                "occupiedOnly",
                "scrollMode"
            ])) {
            return false;
        }
        if (typeof settings.showIdentifiers !== "boolean"
                || typeof settings.showNames !== "boolean"
                || typeof settings.showApplications !== "boolean"
                || typeof settings.maximumApplications !== "number"
                || !Number.isInteger(settings.maximumApplications)
                || settings.maximumApplications < 1
                || settings.maximumApplications > 5
                || typeof settings.occupiedOnly !== "boolean") {
            return false;
        }
        return ["disabled", "normal", "reversed"].includes(
            String(settings.scrollMode)
        );
    }

    objectName: root.activation
        ? "builtinComponentFactory-" + String(
            root.activation.instanceId || "invalid"
        )
        : "builtinComponentFactory-invalid"
    implicitWidth: componentLoader.implicitWidth
    implicitHeight: componentLoader.implicitHeight

    BarWidgetSlot {
        id: componentLoader

        objectName: "builtinComponentLoader"
        anchors.fill: parent
        uprightOnSide: root.verticalBar
        active: root.workspaceFactorySupported
            || root.launcherFactorySupported
            || root.timeFactorySupported || root.notificationsFactorySupported
            || root.activeWindowFactorySupported || root.mediaFactorySupported || root.keyboardFactorySupported
            || root.scratchPadFactorySupported
            || root.weatherFactorySupported
            || root.privacyFactorySupported
            || root.nightLightFactorySupported || root.keepAwakeFactorySupported || root.systemMonitorFactorySupported
            || root.bluetoothFactorySupported || root.powerFactorySupported || root.networkFactorySupported || root.trayFactorySupported || root.audioFactorySupported || root.microphoneFactorySupported
        sourceComponent: root.workspaceFactorySupported
            ? workspaceSwitcherComponent
            : root.launcherFactorySupported
                ? launcherButtonComponent
                : root.timeFactorySupported ? timeComponent
                : root.audioFactorySupported || root.microphoneFactorySupported ? audioComponent
                : root.bluetoothFactorySupported ? bluetoothComponent
                : root.activeWindowFactorySupported ? activeWindowComponent
                : root.mediaFactorySupported ? mediaComponent
                : root.powerFactorySupported ? powerComponent
                : root.keepAwakeFactorySupported ? keepAwakeComponent
                : root.nightLightFactorySupported ? nightLightComponent
                : root.keyboardFactorySupported ? keyboardComponent
                : root.scratchPadFactorySupported ? scratchPadComponent
                : root.weatherFactorySupported ? weatherComponent
                : root.privacyFactorySupported ? privacyComponent
                : root.systemMonitorFactorySupported ? monitorComponent
                : root.networkFactorySupported ? networkComponent
                : root.trayFactorySupported ? trayComponent : notificationsComponent
    }

    Component {
        id: audioComponent
        AudioButton {
            id: deviceButton
            microphone: root.microphoneFactorySupported
            audio: microphone ? MicrophoneClient : AudioClient
            displaySettings: root.settings
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === deviceButton
            onClicked: root.panelRequested(deviceButton, microphone ? BarWidgetPopout.Microphone : BarWidgetPopout.Audio)
        }
    }

    Component {
        id: activeWindowComponent
        ActiveWindowComponent {
            id: windowWidget
            workspaceSource: root.workspaceSource
            outputName: root.outputName
            displaySettings: root.settings
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            activeFocusOnTab: root.keyboardNavigationEnabled && menuAvailable
            selected: root.selectedTrigger === windowWidget
            onPanelRequested: root.panelRequested(windowWidget, BarWidgetPopout.ActiveWindow)
        }
    }

    Component {
        id: mediaComponent
        MediaButton {
            id: mediaButton
            media: root.media
            displaySettings: root.settings
            edge: root.barEdge
            enabled: root.interactive && shown && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === mediaButton
            onClicked: root.panelRequested(mediaButton, BarWidgetPopout.Media)
        }
    }

    Component {
        id: bluetoothComponent
        BluetoothButton {
            id: bluetoothButton
            bluetooth: root.bluetooth
            displaySettings: root.settings
            preferredAddress: ConfigClient.preferredBluetoothAdapter
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === bluetoothButton
            onClicked: root.panelRequested(bluetoothButton, BarWidgetPopout.Bluetooth)
        }
    }

    Component {
        id: powerComponent
        PowerButton {
            id: powerButton
            battery: PowerBattery.battery
            edge: root.barEdge
            instanceId: root.activation.instanceId
            displaySettings: root.settings
            enabled: root.interactive && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === powerButton
            onClicked: root.panelRequested(powerButton, BarWidgetPopout.Power)
        }
    }

    Component {
        id: keepAwakeComponent
        KeepAwakeButton {
            id: keepAwakeButton
            provider: KeepAwake
            displaySettings: root.settings
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === keepAwakeButton
            onMenuRequested: if (enabled) root.panelRequested(keepAwakeButton, BarWidgetPopout.KeepAwake)
        }
    }

    Component {
        id: nightLightComponent
        NightLightButton {
            id: nightLightButton
            provider: ConfigClient
            displaySettings: root.settings
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === nightLightButton
            onMenuRequested: if (enabled) root.panelRequested(nightLightButton, BarWidgetPopout.NightLight)
        }
    }

    Component {
        id: privacyComponent
        PrivacyIndicatorButton {
            id: privacyButton
            displaySettings: root.settings
            monitor: root.captureMonitor
            edge: root.barEdge
            enabled: root.interactive && shown && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === privacyButton
            onClicked: if (enabled) root.panelRequested(privacyButton, BarWidgetPopout.PrivacyIndicator)
        }
    }

    Component {
        id: weatherComponent
        WeatherButton {
            id: weatherButton
            displaySettings: root.settings
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            property bool subscribed: false
            property string pinnedPlace: ""
            forecast: SessionLockState.desktopVisible ? WeatherFormat.forecastFor(WeatherClient.state, placeId) : ({})
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === weatherButton
            onClicked: if (enabled) root.panelRequested(weatherButton, BarWidgetPopout.Weather)
            function setPin(next: string) {
                if (pinnedPlace === next)
                    return;
                if (pinnedPlace)
                    WeatherClient.unpin(pinnedPlace);
                pinnedPlace = next;
                if (pinnedPlace)
                    WeatherClient.pin(pinnedPlace);
            }
            onPlaceIdChanged: if (subscribed) setPin(placeId)
            Component.onCompleted: {
                WeatherClient.subscribe();
                subscribed = true;
                setPin(placeId);
            }
            Component.onDestruction: {
                subscribed = false;
                setPin("");
                WeatherClient.unsubscribe();
            }
        }
    }

    Component {
        id: scratchPadComponent
        ScratchPadButton {
            id: scratchButton
            displaySettings: root.settings
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            hasText: enabled && ScratchPad.hasText
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === scratchButton
            onClicked: if (enabled) root.panelRequested(scratchButton, BarWidgetPopout.ScratchPad)
        }
    }

    Component {
        id: keyboardComponent
        KeyboardLayoutButton {
            id: layoutButton
            displaySettings: root.settings
            keyboard: root.keyboardSource?.keyboardFor(selector) ?? null
            switching: root.keyboardSource?.switching ?? false
            error: root.keyboardSource?.errorFor(selector) ?? ""
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === layoutButton
            onMenuRequested: if (enabled) root.panelRequested(layoutButton, BarWidgetPopout.KeyboardLayout)
            onLayoutRequested: index => {
                if (enabled)
                    root.keyboardSource?.select(index, layoutButton);
            }
        }
    }

    Component {
        id: monitorComponent
        SystemMonitorButton {
            id: monitorButton
            displaySettings: root.settings
            monitor: root.systemMonitor
            applicationSourceReady: enabled && selected && !!root.workspaceSource?.available && !!root.workspaceSource?.live
            applicationWindows: {
                if (!applicationSourceReady || !applicationsExpanded || !displaySettings.showApplications)
                    return [];
                const windows = Protocol.applicationWindows(root.workspaceSource.snapshot);
                for (const window of windows) {
                    const entry = window.appId
                        ? DesktopEntries.byId(window.appId) || DesktopEntries.heuristicLookup(window.appId) : null;
                    window.name = entry?.name || window.appId || qsTr("Application %1").arg(window.pid);
                    window.icon = entry?.icon ? Quickshell.iconPath(entry.icon, true) : "";
                }
                return windows;
            }
            canCloseApplications: applicationSourceReady && !!root.workspaceSource?.windowActionsAvailable
            onCloseApplicationRequested: windows => {
                if (canCloseApplications && applicationsExpanded)
                    root.workspaceSource.closeApplication(windows);
            }
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === monitorButton
            onClicked: root.panelRequested(monitorButton, BarWidgetPopout.SystemMonitor)
        }
    }

    Component {
        id: networkComponent
        NetworkButton {
            id: networkButton
            displaySettings: root.settings
            network: root.network
            edge: root.barEdge
            enabled: root.interactive && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === networkButton
            onClicked: root.panelRequested(networkButton, BarWidgetPopout.Network)
        }
    }

    Component {
        id: trayComponent
        SystemTrayWidget {
            edge: root.barEdge
            items: SessionLockState.desktopVisible ? TrayClient.items : []
            client: TrayClient
            preferences: ConfigClient.trayPreferences
            organizer: ConfigClient
            iconResolver: name => Quickshell.iconPath(name, true)
            interactive: root.interactive && SessionLockState.desktopVisible
            keyboardNavigationEnabled: root.keyboardNavigationEnabled
            selectedTrigger: root.selectedTrigger
            onPanelRequested: trigger => root.panelRequested(trigger, BarWidgetPopout.Tray)
            onActivated: trigger => root.panelRequested(trigger, BarWidgetPopout.NoPanel)
        }
    }

    Component {
        id: notificationsComponent
        NotificationButton {
            id: bell
            enabled: root.interactive && SessionLockState.desktopVisible
            focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
            selected: root.selectedTrigger === bell
            notificationCount: enabled ? NotificationBannerClient.activeCount : 0
            onClicked: root.panelRequested(bell, BarWidgetPopout.Notifications)
        }
    }

    Component {
        id: timeComponent
        TimeComponent {
            id: clock
            selected: root.selectedTrigger === clock
            clockService: SessionLockState.desktopVisible && ComponentConfigClient.available
                && ComponentConfigClient.snapshot.components?.["io.github.coastlinesec.hyprshelld.clockd"]?.enabled === true
                ? ClockClient : null
            vertical: root.verticalBar
            activation: root.activation
            interactive: root.interactive
            keyboardNavigationEnabled: root.keyboardNavigationEnabled
            animationsEnabled: root.animationsEnabled
            onClockRequested: root.panelRequested(clock, BarWidgetPopout.Calendar)
            onRequested: {
                if (opensCalendar)
                    root.panelRequested(clock, BarWidgetPopout.Calendar);
                else
                    root.timeSettingsRequested();
            }
        }
    }

    Component {
        id: launcherButtonComponent

        LauncherButtonComponent {
            activation: root.activation
            outputName: root.outputName
            interactive: root.interactive
            keyboardNavigationEnabled:
                root.keyboardNavigationEnabled
            animationsEnabled: root.animationsEnabled

            onLauncherRequested: outputName => {
                root.launcherRequested(outputName);
            }
        }
    }

    Component {
        id: workspaceSwitcherComponent

        WorkspaceSwitcherComponent {
            vertical: root.verticalBar
            activation: root.activation
            outputName: root.outputName
            workspaceSource: root.workspaceSource
            interactive: root.interactive
            keyboardNavigationEnabled:
                root.keyboardNavigationEnabled
            animationsEnabled: root.animationsEnabled
        }
    }
}
