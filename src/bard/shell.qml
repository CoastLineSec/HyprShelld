//@ pragma ShellId hyprshelld-bard
//@ pragma StateDir $BASE/hyprshelld/bard
//@ pragma CacheDir $BASE/hyprshelld/bard
//@ pragma DataDir $BASE/hyprshelld/bard

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import Quickshell.Services.Mpris
import "SettingsLaunch.js" as SettingsLaunch
import HyprShelld.Client
import HyprShelld.UI
import HyprShelld.Dock

ShellRoot {
    id: root

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ShellTime; property: "preferenceProvider"; value: ConfigClient }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding {
        target: ControlMetrics
        property: "animationsEnabled"
        value: CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
    }

    // Defer the first layer reservation until Configd has answered the initial read.
    readonly property var frameScreens: ConfigClient.initialSnapshotPending ? []
        : Quickshell.screens.filter(screen => FrameGeometry.appliesToOutput(
            ConfigClient.connectedFrameEnabled, ConfigClient.connectedFrameOutput, screen.name))
    readonly property var barScreens: {
        if (ConfigClient.initialSnapshotPending)
            return [];
        const selected = ConfigClient.standaloneBarOutput;
        return Quickshell.screens.filter(screen => !selected || screen.name === selected
            || root.frameScreens.includes(screen));
    }

    readonly property string standaloneVisibilityMode: ConfigClient.available
        ? ConfigClient.standaloneBarVisibilityMode : "always"

    LazyLoader {
        id: overlapTracker
        active: root.standaloneVisibilityMode === "dodge"
            && root.barScreens.some(screen => !root.frameScreens.includes(screen))
        PanelWindowTracker {}
    }

    readonly property bool desktopVisible: SessionLockState.desktopVisible
    onDesktopVisibleChanged: {
        ComponentRuntimeClient.setDesktopVisible(desktopVisible);
        if (!desktopVisible) {
            overviewScreen = null;
            clearPopout();
            updateBanner();
        }
    }

    // Keep the request independent of any one bar's visibility. Auto-hide
    // and fullscreen unmap bars, which also invalidates a surface inhibitor.
    Binding {
        target: KeepAwake
        property: "permitted"
        value: root.desktopVisible && root.barScreens.length > 0
            && bars.instances.some(output => (output as BarOutput)?.hasKeepAwake)
    }
    LazyLoader {
        active: KeepAwake.displayRequested && root.desktopVisible
        PanelWindow { // qmllint disable uncreatable-type
            id: idleSurface
            screen: root.barScreens[0] ?? null
            color: "transparent"
            surfaceFormat.opaque: false
            implicitWidth: 1
            implicitHeight: 1
            exclusionMode: ExclusionMode.Ignore
            anchors { top: true; left: true }
            mask: Region {}
            WlrLayershell.layer: WlrLayer.Bottom
            WlrLayershell.namespace: "hyprshelld:keep-awake"
            WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
            // Hyprland checks visibility when the inhibitor is created.
            // Wait for the first buffer commit, not just window creation.
            property bool mapped: false
            Connections {
                target: idleSurface.contentItem.Window.window
                function onFrameSwapped() {
                    idleSurface.mapped = true;
                }
            }
            IdleInhibitor {
                window: idleSurface
                enabled: idleSurface.mapped && KeepAwake.displayRequested && root.desktopVisible
            }
        }
    }

    IncomingFirewallPrompt { id: firewallPrompt; desktopVisible: root.desktopVisible }

    property ShellScreen overviewScreen: null

    function toggleOverview(output: string) {
        if (!desktopVisible || overviewScreen) {
            overviewScreen = null;
            return;
        }
        const target = barScreens.find(screen => screen.name === output);
        if (!target)
            return;
        clearPopout();
        overviewScreen = target;
    }

    function activateOverviewWindow(target) {
        const output = overviewScreen;
        overviewScreen = null;
        // Let the overview release keyboard focus before activating the chosen window.
        Qt.callLater(() => {
            if (root.desktopVisible && !root.overviewScreen && output && root.barScreens.includes(output)
                    && target && ToplevelManager.toplevels.values.includes(target) && !target.parent
                    && target.screens.includes(output))
                target.activate();
        });
    }

    GlobalShortcut {
        appid: "hyprshelld"
        name: "overview"
        description: qsTr("Toggle window overview")
        onPressed: root.toggleOverview(Hyprland.focusedMonitor?.name ?? "")
    }

    LazyLoader {
        active: root.desktopVisible && !!root.overviewScreen
        OverviewSurface {
            output: root.overviewScreen
            permitted: root.desktopVisible
            onDismissed: root.overviewScreen = null
            onSelected: target => root.activateOverviewWindow(target)
        }
    }

    // Hardware keys and every output share one selection, even without a media widget.
    MediaSession {
        id: mediaSession
        active: root.desktopVisible
        pausedState: MprisPlaybackState.Paused
        readonly property var playerModel: active ? Mpris.players : null
        sources: playerModel?.values ?? []
    }
    GlobalShortcut {
        appid: "hyprshelld"
        name: "media-play-pause"
        description: qsTr("Play or pause media")
        onPressed: mediaSession.togglePlaying()
    }
    GlobalShortcut {
        appid: "hyprshelld"
        name: "media-play"
        description: qsTr("Play media")
        onPressed: mediaSession.play()
    }
    GlobalShortcut {
        appid: "hyprshelld"
        name: "media-pause"
        description: qsTr("Pause media")
        onPressed: mediaSession.pause()
    }
    GlobalShortcut {
        appid: "hyprshelld"
        name: "media-previous"
        description: qsTr("Previous track")
        onPressed: mediaSession.previous()
    }
    GlobalShortcut {
        appid: "hyprshelld"
        name: "media-next"
        description: qsTr("Next track")
        onPressed: mediaSession.next()
    }
    GlobalShortcut {
        appid: "hyprshelld"
        name: "media-stop"
        description: qsTr("Stop playback")
        onPressed: mediaSession.stop()
    }

    readonly property bool controlCenterActive: desktopVisible && popoutOpen && popoutKind === BarWidgetPopout.ControlCenter
    BluetoothClient {
        id: bluetoothStatus
        readonly property string selectedAddress: BluetoothSelection.findAdapter(adapters,
            ConfigClient.preferredBluetoothAdapter)?.address ?? ""
        readoutAdapter: active && (root.controlCenterActive || bars.instances.some(output => (output as BarOutput)?.showsBluetoothReadout))
            ? selectedAddress : ""
        deviceAdapter: active && root.popoutOpen && root.popoutKind === BarWidgetPopout.Bluetooth
            ? ((root.popoutTrigger as BluetoothButton)?.adapter?.address ?? "") : ""
        active: root.desktopVisible && (root.controlCenterActive || bars.instances.some(output => (output as BarOutput)?.showsBluetooth))
    }

    KeyboardLayoutSource {
        id: keyboardLayouts
        socketPath: Hyprland.requestSocketPath
        active: root.desktopVisible && selectors.length > 0
        selectors: {
            const names = [];
            for (const instance of bars.instances) {
                const output = instance as BarOutput;
                if (output?.showsKeyboardLayout)
                    names.push(...output.keyboardSelectors);
            }
            return [...new Set(names)];
        }
        monitorLocks: (root.popoutOpen && root.popoutKind === BarWidgetPopout.KeyboardLayout)
            || bars.instances.some(output => (output as BarOutput)?.showsLockIndicators)
        onSwitched: button => {
            if (root.popoutKind === BarWidgetPopout.KeyboardLayout && root.popoutTrigger === button)
                root.popoutOpen = false;
        }
    }

    // Keep watching across temporary bar hides, including fullscreen shares.
    CaptureMonitor {
        id: privacyCapture
        checkUsbCameras: enabled && bars.instances.some(output => (output as BarOutput)?.hasUsbCameraCheck)
        compositorLive: hyprlandWorkspaceSource.live
        enabled: root.desktopVisible && bars.instances.some(output => (output as BarOutput)?.hasPrivacyIndicator)
    }

    SystemMonitorClient {
        id: hardware
        monitorGpus: gpuDevices.length > 0
        gpuDevices: {
            const ids = [];
            if (!active)
                return ids;
            for (const instance of bars.instances) {
                const output = instance as BarOutput;
                if (output?.showsSystemMonitor)
                    ids.push(...output.barGpuDevices);
            }
            const button = root.popoutTrigger as SystemMonitorButton;
            if (root.popoutOpen && root.popoutKind === BarWidgetPopout.SystemMonitor
                    && button?.displaySettings?.showGpu === true)
                ids.push(button.gpuSelection);
            return ids;
        }
        monitorStorage: active && root.popoutOpen && root.popoutKind === BarWidgetPopout.SystemMonitor
            && (root.popoutTrigger as SystemMonitorButton)?.displaySettings?.showStorage === true
        monitorDriveHealth: monitorStorage
            && (root.popoutTrigger as SystemMonitorButton)?.displaySettings?.showDriveHealth === true
        applicationPids: {
            const button = root.popoutTrigger as SystemMonitorButton;
            if (!active || !root.popoutOpen || root.popoutKind !== BarWidgetPopout.SystemMonitor
                    || !button?.applicationsExpanded || button.displaySettings.showApplications !== true)
                return [];
            return button.applicationWindows.map(window => window.pid);
        }
        monitorSensors: active && root.popoutOpen && root.popoutKind === BarWidgetPopout.SystemMonitor
            && (root.popoutTrigger as SystemMonitorButton)?.displaySettings?.showSensors === true
        monitorVMs: active && root.popoutOpen && root.popoutKind === BarWidgetPopout.SystemMonitor
            && (root.popoutTrigger as SystemMonitorButton)?.displaySettings?.showVirtualMachines === true
        active: root.desktopVisible && bars.instances.some(output => (output as BarOutput)?.showsSystemMonitor)
    }

    NetworkClient {
        id: networkStatus
        active: root.desktopVisible && (root.controlCenterActive || bars.instances.some(output => (output as BarOutput)?.showsNetwork))
    }

    Binding {
        target: PowerBattery
        property: "active"
        value: root.desktopVisible && bars.instances.some(output => (output as BarOutput)?.showsPower)
    }

    // A single lease spans all outputs, lock transitions and temporary bar hides.
    Binding {
        target: TrayClient
        property: "enabled"
        value: bars.instances.some(output => (output as BarOutput)?.hasTrayWidget)
    }
    Binding {
        target: NotificationBannerClient
        property: "enabled"
        value: presentation.enabled
    }

    readonly property FrameDockOutputs panelLayers: panelLayerLoader.item as FrameDockOutputs
    LazyLoader {
        id: panelLayerLoader
        active: root.frameScreens.length > 0 || (!!root.popoutSource && !root.popoutSource.connectedFrameEnabled)
        FrameDockOutputs { socketPath: Hyprland.requestSocketPath }
    }

    // Both the frame aperture and the standalone popout use the painted dock length.
    LazyLoader {
        id: dockAppsLoader
        active: root.frameScreens.some(screen => root.panelLayers?.outputs.includes(screen.name))
            || (!!root.popoutSource && !root.popoutSource.connectedFrameEnabled
                && (!!root.panelLayers?.layers[root.popoutSource.outputName]?.["hyprshelld:dock"]
                    || !!root.panelLayers?.layers[root.popoutSource.outputName]?.["hyprshelld:dock-reveal"]))
        DockApplications {}
    }
    readonly property DockApplications dockApps: dockAppsLoader.item as DockApplications

    readonly property string sampleMode: Quickshell.env("HYPRSHELLD_BAR_POPOUT_SAMPLE") ?? ""
    readonly property bool sampleEnabled: ["1", "left", "center", "right"].includes(sampleMode)
        && ConfigClient.available
    property BarSurface popoutSource: null
    property Item popoutTrigger: null
    property string popoutPlacement: "right"
    property int popoutKind: BarWidgetPopout.NoPanel
    onPopoutTriggerChanged: { if (!popoutTrigger && popoutSource) clearPopout(); }
    property bool popoutOpen: false

    property var bannerNotice: null
    // Retain the original output through closing motion, including when
    // the focused display changes while an application updates its text.
    property string bannerOutput: ""
    property bool bannerFramed: false
    readonly property var bannerScreen: Quickshell.screens.find(s => s.name === bannerOutput) ?? null
    readonly property BarOutput bannerHost: bars.instances.find(
        output => (output as BarOutput)?.sourceBar.outputName === bannerOutput) as BarOutput
    readonly property BarSurface bannerBar: bannerHost?.sourceBar ?? null
    readonly property bool bannerPermitted: presentation.permitted

    NotificationPlacement {
        id: presentation
        enabled: root.desktopVisible && ConfigClient.available
        outputAvailable: !!root.bannerScreen && root.bannerFramed === root.frameScreens.includes(root.bannerScreen)
        fullscreen: hyprlandWorkspaceSource.coveringModeForOutput(root.bannerOutput) === 2
        framed: root.bannerFramed
        centerOpen: root.popoutOpen && root.popoutSource?.outputName === root.bannerOutput
            && root.popoutKind === BarWidgetPopout.Notifications
        notification: root.bannerNotice
        panelRequested: root.popoutOpen
        panel: root.bannerHost?.panelBounds ?? Qt.rect(0, 0, 0, 0)
        firewall: root.bannerOutput === firewallPrompt.outputName
            ? Qt.rect(corner.work.right - gap - firewallPrompt.occupiedWidth, corner.work.y + gap,
                      firewallPrompt.occupiedWidth, firewallPrompt.occupiedHeight)
            : Qt.rect(0, 0, 0, 0)
        area: corner.area
        cardSize: corner.cardSize
        cardVisible: corner.visible
        onWorkAreaRequested: Hyprland.refreshMonitors()
    }
    readonly property var frameNotice: bannerFramed && bannerPermitted ? bannerNotice : null

    function withdrawBanner() {
        bannerNotice = null;
        NotificationBannerClient.withdrawBanner();
    }

    function updateBanner() {
        const id = NotificationBannerClient.notificationId;
        if (!desktopVisible || !id) {
            bannerNotice = null;
            return;
        }
        const fresh = id !== bannerNotice?.id;
        if (fresh) {
            bannerNotice = null;
            const focused = Hyprland.focusedMonitor?.name ?? "";
            const output = Quickshell.screens.find(s => s.name === focused) ?? Quickshell.screens[0];
            bannerOutput = output?.name ?? "";
            bannerFramed = frameScreens.includes(output);
        }
        if (!bannerPermitted) {
            withdrawBanner();
            return;
        }
        const side = !fresh ? bannerNotice.side : !bannerFramed ? corner.cornerFor(bannerBar)
            : popoutSource?.outputName === bannerOutput && popoutPlacement === "left" ? "left" : "right";
        bannerNotice = { id, output: bannerOutput, side,
            appName: NotificationBannerClient.appName, summary: NotificationBannerClient.summary,
            body: NotificationBannerClient.body, critical: NotificationBannerClient.critical,
            version: NotificationBannerClient.bannerVersion || NotificationBannerClient.actionToken,
            token: NotificationBannerClient.actionToken, actions: NotificationBannerClient.actionLabels };
    }

    onBannerPermittedChanged: { if (!bannerPermitted && bannerNotice) withdrawBanner(); }

    Connections {
        target: NotificationBannerClient
        function onChanged() { root.updateBanner(); }
    }

    NotificationCorner {
        id: corner
        output: root.bannerScreen ?? Quickshell.screens[0] ?? null
        permitted: !root.bannerFramed && root.bannerPermitted
        placement: presentation
        bar: root.bannerBar
    }

    function togglePopout(source: BarSurface, trigger: Item, placement: string, kind: int) {
        if ((!desktopVisible && kind !== BarWidgetPopout.Sample) || !source.widgetsAvailable || !trigger || trigger.width <= 0)
            return;
        overviewScreen = null;
        if (kind === BarWidgetPopout.NoPanel) {
            popoutOpen = false;
            return;
        }
        const sameTrigger = popoutSource === source && popoutTrigger === trigger && popoutKind === kind;
        if (!sameTrigger || !popoutOpen) {
            const tray = trigger as TrayButton;
            if (kind === BarWidgetPopout.Tray && tray && !tray.overflow && !tray.organizing) {
                if (!TrayClient.openMenu(tray.token))
                    return;
            } else if (popoutKind === BarWidgetPopout.Tray) {
                TrayClient.closeMenu();
            }
        }
        popoutSource = source;
        popoutTrigger = trigger;
        popoutPlacement = placement;
        popoutKind = kind;
        popoutOpen = !sameTrigger || !popoutOpen;
    }

    function openSettings(route, anchor, powerWidget) {
        overviewScreen = null;
        clearPopout();
        Quickshell.execDetached(SettingsLaunch.command(route, anchor, powerWidget));
    }

    function clearPopout() {
        popoutOpen = false;
        if (popoutKind === BarWidgetPopout.Tray)
            TrayClient.closeMenu();
        popoutSource = null;
        popoutTrigger = null;
        popoutKind = BarWidgetPopout.NoPanel;
    }

    // Changes in the app list can reassign a cell before the panel retracts.
    // Never leave an old menu attached to another application.
    readonly property TrayButton trayAnchor: popoutTrigger as TrayButton
    readonly property bool trayAnchorValid: popoutKind !== BarWidgetPopout.Tray
        || (!!trayAnchor && trayAnchor.visible && TrayClient.available
            && (trayAnchor.organizing ? (trayAnchor.overflow
                ? trayAnchor.overflowItems.some(row => row.token === trayAnchor.organizeToken)
                : trayAnchor.token === trayAnchor.organizeToken)
                : trayAnchor.overflow ? trayAnchor.overflowItems.length > 0
                && (!TrayClient.menuToken || trayAnchor.overflowItems.some(row => row.token === TrayClient.menuToken))
                : trayAnchor.token === TrayClient.menuToken))
    readonly property bool mediaAnchorValid: popoutKind !== BarWidgetPopout.Media
        || !!(popoutTrigger as MediaButton)?.shown
    readonly property bool privacyAnchorValid: popoutKind !== BarWidgetPopout.PrivacyIndicator
        || !!(popoutTrigger as PrivacyIndicatorButton)?.shown
    // A direct switch to another widget updates the trigger and kind in sequence.
    function checkPanelAnchor() {
        if (!trayAnchorValid || !mediaAnchorValid || !privacyAnchorValid)
            clearPopout();
    }
    onTrayAnchorValidChanged: { if (!trayAnchorValid) Qt.callLater(checkPanelAnchor); }
    onMediaAnchorValidChanged: { if (!mediaAnchorValid) Qt.callLater(checkPanelAnchor); }
    onPrivacyAnchorValidChanged: { if (!privacyAnchorValid) Qt.callLater(checkPanelAnchor); }
    onPopoutSourceChanged: { if (!popoutSource) popoutOpen = false; }

    property bool failureNoticeVisible: false
    property string failureNoticeScreenName: ""
    property string failureNoticeText: ""
    property bool coordinatorFailureLatched: false
    readonly property bool targetQuiescing: shellRuntimeStatus.available
        && (shellRuntimeStatus.targetState === "inactive"
            || shellRuntimeStatus.targetState === "deactivating")
    readonly property int stoppedComponentCount: CoordinatorClient.available
        ? Object.keys(CoordinatorClient.componentStates).filter(unit =>
            unit !== root.bardUnitName
                && (unit !== "hyprshelld-dockd.service" || ConfigClient.dockEnabled)
                && CoordinatorClient.componentStates[unit] === "inactive").length
        : 0
    readonly property bool shellDegraded: !targetQuiescing && (
        coordinatorFailureLatched || !CoordinatorClient.healthy || stoppedComponentCount > 0)
    readonly property string healthSummary: {
        if (coordinatorFailureLatched && !CoordinatorClient.healthy)
            return qsTr("Multiple HyprShelld components need attention.");
        if (coordinatorFailureLatched)
            return qsTr("Shell health needs attention.");
        if (CoordinatorClient.failureSummary.length > 0)
            return CoordinatorClient.failureSummary;
        if (stoppedComponentCount > 0)
            return stoppedComponentCount === 1 ? qsTr("1 desktop service stopped")
                : qsTr("%1 desktop services stopped").arg(stoppedComponentCount);
        return CoordinatorClient.healthy
            ? ""
            : qsTr("A HyprShelld component needs attention.");
    }
    readonly property string bardUnitName: "hyprshelld-bard.service"
    readonly property string coordinatorUnitName: "hyprshelld.service"

    HyprlandWorkspaceSource {
        id: hyprlandWorkspaceSource
        trackWindowTitles: root.desktopVisible && bars.instances.some(output => (output as BarOutput)?.showsWindowTitles)

        requestSocketPath: Hyprland.requestSocketPath
        eventSocketPath: Hyprland.eventSocketPath
        onDispatchRequested: command => Hyprland.dispatch(command)
        onKeyboardChanged: keyboardLayouts.layoutChanged()
        onCaptureChanged: (started, kind) => privacyCapture.captureChanged(started, kind)
        onDockLayersChanged: closing => root.panelLayers?.refreshAfterLayerEvent(closing)
    }

    function containsDisplayableFailure(unitNames) {
        for (let index = 0; index < unitNames.length; ++index) {
            if (unitNames[index] !== root.bardUnitName)
                return true;
        }

        return false;
    }

    function firstScreenName() {
        return barScreens.length > 0
            ? barScreens[0].name
            : "";
    }

    function hasDisplayableFailure() {
        return !root.targetQuiescing && (root.coordinatorFailureLatched
            || root.containsDisplayableFailure(CoordinatorClient.failedUnits));
    }

    function setCoordinatorFailureLatched(failed) {
        if (root.coordinatorFailureLatched === failed)
            return;

        root.coordinatorFailureLatched = failed;
        if (failed) {
            root.showFailureNotice(
                root.healthSummary,
                [root.coordinatorUnitName]
            );
        } else {
            root.reconcileFailureNotice();
        }
    }

    function reconcileCoordinatorFailure() {
        if (CoordinatorClient.available || root.targetQuiescing) {
            root.setCoordinatorFailureLatched(false);
            if (root.targetQuiescing)
                root.dismissFailureNotice();
            return;
        }

        if (!shellRuntimeStatus.available)
            return;

        if (shellRuntimeStatus.coordinatorState === "failed")
            root.setCoordinatorFailureLatched(true);
        else if (shellRuntimeStatus.coordinatorState === "active")
            root.setCoordinatorFailureLatched(false);
    }

    function dismissFailureNotice() {
        failureNoticeTimer.stop();
        root.failureNoticeVisible = false;
        root.failureNoticeScreenName = "";
        root.failureNoticeText = "";
    }

    function showFailureNotice(summary, newlyFailedUnits) {
        if (root.targetQuiescing || !root.containsDisplayableFailure(newlyFailedUnits))
            return;

        const screenName = root.firstScreenName();
        if (screenName.length === 0)
            return;

        root.failureNoticeScreenName = screenName;
        root.failureNoticeText = summary.length > 0
            ? summary
            : qsTr("A HyprShelld component needs attention.");
        root.failureNoticeVisible = true;
        failureNoticeTimer.restart();
    }

    function reconcileFailureNotice() {
        if (!root.hasDisplayableFailure()) {
            root.dismissFailureNotice();
        } else if (root.failureNoticeVisible) {
            root.failureNoticeText = root.healthSummary.length > 0
                ? root.healthSummary
                : qsTr("A HyprShelld component needs attention.");
        }
    }

    function reconcileFailureNoticeScreen() {
        if (!root.failureNoticeVisible)
            return;

        for (let index = 0; index < barScreens.length; ++index) {
            if (barScreens[index].name
                    === root.failureNoticeScreenName) {
                return;
            }
        }

        const screenName = root.firstScreenName();
        if (screenName.length === 0) {
            root.dismissFailureNotice();
        } else {
            root.failureNoticeScreenName = screenName;
        }
    }

    function authorizeRuntimePlan() {
        if (barScreens.length === 0) {
            ComponentRuntimeClient.cancelCurrentPlanAuthorization();
            return;
        }
        if (!ComponentRuntimeClient.planCurrent) {
            return;
        }
        ComponentRuntimeClient.authorizeCurrentPlan();
    }

    Component.onCompleted: {
        ComponentRuntimeClient.setDesktopVisible(root.desktopVisible);
        root.authorizeRuntimePlan();
        root.updateBanner();
    }
    Component.onDestruction: ComponentRuntimeClient.cancelCurrentPlanAuthorization()

    LauncherRequest { id: launcherRequest }

    Connections {
        target: ComponentRuntimeClient

        function onAvailableChanged() {
            if (ComponentRuntimeClient.available)
                ComponentRuntimeClient.setDesktopVisible(root.desktopVisible);
        }

        function onPlanChanged() {
            Qt.callLater(root.authorizeRuntimePlan);
        }

        function onPlanStateChanged() {
            Qt.callLater(root.authorizeRuntimePlan);
        }
    }

    ShellRuntimeStatus {
        id: shellRuntimeStatus

        active: !CoordinatorClient.available
        onAvailableChanged: root.reconcileCoordinatorFailure()
        onStatesChanged: root.reconcileCoordinatorFailure()
    }

    Connections {
        target: CoordinatorClient

        function onPersistentFailureAdded(summary, unitNames) {
            root.showFailureNotice(
                root.healthSummary.length > 0
                    ? root.healthSummary
                    : summary,
                unitNames
            );
        }

        function onHealthChanged() {
            root.reconcileCoordinatorFailure();
            root.reconcileFailureNotice();
        }

        function onAvailableChanged() {
            root.reconcileCoordinatorFailure();
        }
    }

    onBarScreensChanged: {
        if (overviewScreen && !barScreens.includes(overviewScreen))
            overviewScreen = null;
        if (popoutSource && !barScreens.includes(popoutSource.modelData))
            clearPopout();
        reconcileFailureNoticeScreen();
        Qt.callLater(root.authorizeRuntimePlan);
    }

    Connections {
        target: Quickshell
        function onScreensChanged() {
            root.panelLayers?.refresh();
        }
    }

    Timer {
        id: failureNoticeTimer

        interval: 6000
        repeat: false
        onTriggered: root.dismissFailureNotice()
    }

    component BarOutput: Scope {
        id: output
        required property var modelData
        readonly property bool showsBluetooth: barSurface.visible && barSurface.widgetsAvailable && barSurface.hasBluetoothWidget
        readonly property bool showsBluetoothReadout: showsBluetooth && barSurface.hasBluetoothReadout
        readonly property bool showsWindowTitles: barSurface.visible && barSurface.widgetsAvailable && barSurface.showsWindowTitles
        readonly property bool hasKeepAwake: barSurface.hasKeepAwakeWidget
        readonly property bool showsPower: barSurface.visible && barSurface.widgetsAvailable && barSurface.hasPowerWidget
        readonly property var keyboardSelectors: barSurface.keyboardSelectors
        readonly property bool showsKeyboardLayout: barSurface.visible && barSurface.widgetsAvailable && keyboardSelectors.length > 0
        readonly property bool showsLockIndicators: showsKeyboardLayout && barSurface.hasLockIndicators
        readonly property bool showsSystemMonitor: barSurface.visible && barSurface.widgetsAvailable && barSurface.hasSystemMonitor
        readonly property var barGpuDevices: barSurface.barGpuDevices
        readonly property bool showsNetwork: barSurface.visible && barSurface.widgetsAvailable && barSurface.hasNetworkWidget
        readonly property bool hasTrayWidget: barSurface.hasTrayWidget
        readonly property bool hasPrivacyIndicator: barSurface.hasPrivacyIndicator
        readonly property bool hasUsbCameraCheck: barSurface.hasUsbCameraCheck
        readonly property BarSurface sourceBar: barSurface
        readonly property rect panelBounds: (standalonePanel.item as BarPopoutSurface)?.occupiedBounds
            ?? Qt.rect(0, 0, 0, 0)

        BarSurface {
            id: barSurface
            modelData: output.modelData
            bluetooth: bluetoothStatus
            media: mediaSession
            keyboardSource: keyboardLayouts
            captureMonitor: privacyCapture
            systemMonitor: hardware.reading
            network: networkStatus
            connectedFrameEnabled: root.frameScreens.includes(barSurface.modelData)
            visibilityMode: connectedFrameEnabled ? "always" : root.standaloneVisibilityMode
            windowTracker: overlapTracker.item as PanelWindowTracker
            onEdgeChanged: {
                if (root.popoutSource === barSurface)
                    root.clearPopout();
            }
            onConnectedFrameEnabledChanged: {
                if (root.popoutSource === barSurface)
                    root.clearPopout();
            }
            LazyLoader {
                // The window can report Qt's primary screen before its assigned output.
                active: barSurface.connectedFrameEnabled && !!barSurface.modelData
                ConnectedFrame {
                    sourceBar: barSurface
                    notificationPresentationAllowed: root.desktopVisible && !barSurface.fullscreen
                    notice: root.frameNotice?.output === barSurface.outputName ? root.frameNotice : null
                    railThickness: ConfigClient.frameRailThickness
                    innerRadius: ConfigClient.frameInnerRadius
                    dockItemCount: root.dockApps?.items.length ?? 1
                    hasDock: !!root.panelLayers && root.panelLayers.outputs.includes(barSurface.outputName)
                }
            }
            samplePlacement: root.sampleMode === "left" || root.sampleMode === "center" ? root.sampleMode : "right"
            sampleEnabled: root.sampleEnabled && widgetsAvailable
            // Reparenting during a layout update can briefly detach the control.
            // Withdraw the panel if layout settles without a visible anchor.
            function clearUnavailableTrigger() {
                if (popoutActive && popoutAnchor.width <= 0)
                    root.clearPopout();
            }
            onPopoutAnchorChanged: {
                if (popoutActive && popoutAnchor.width <= 0)
                    Qt.callLater(clearUnavailableTrigger);
            }
            onWidgetsAvailableChanged: {
                if (!widgetsAvailable && root.popoutSource === barSurface)
                    root.clearPopout();
            }
            onSampleEnabledChanged: {
                if (!sampleEnabled && root.popoutSource === barSurface && root.popoutKind === BarWidgetPopout.Sample)
                    root.clearPopout();
            }
            Component.onDestruction: {
                if (root.popoutSource === barSurface)
                    root.clearPopout();
            }
            popoutActive: root.popoutSource === barSurface
            popoutOpen: root.popoutOpen && popoutActive
            popoutTrigger: popoutActive ? root.popoutTrigger : null
            popoutPlacement: root.popoutPlacement
            popoutKind: popoutActive ? root.popoutKind : BarWidgetPopout.NoPanel
            onPopoutDismissRequested: { if (popoutActive) root.popoutOpen = false; }
            onPopoutClosedCompletely: {
                if (popoutActive && !root.popoutOpen)
                    root.clearPopout();
            }
            onPopoutRequested: (trigger, placement, kind) => root.togglePopout(barSurface, trigger, placement, kind)
            onVisibleChanged: {
                if (!visible && root.popoutSource === barSurface)
                    root.clearPopout();
            }
            LazyLoader {
                id: standalonePanel
                active: barSurface.popoutActive && !barSurface.connectedFrameEnabled
                BarPopoutSurface {
                    sourceBar: barSurface
                    layers: root.panelLayers
                    dockItemCount: root.dockApps?.items.length ?? 1
                    yieldToCard: barSurface.outputName === root.bannerOutput && presentation.shieldPanel
                    requestedOpen: barSurface.popoutOpen
                    onDismissRequested: barSurface.popoutDismissRequested()
                    onClosedCompletely: barSurface.popoutClosedCompletely()
                }
            }
            workspaceSource: hyprlandWorkspaceSource
            shellInnerSpacing: ConfigClient.shellInnerSpacing
            shellOuterSpacing: ConfigClient.shellOuterSpacing
            shellDegraded: root.shellDegraded
            healthSummary: root.healthSummary
            failureNoticeActive: root.failureNoticeVisible
            failureNoticeScreenName: root.failureNoticeScreenName
            failureNoticeText: root.failureNoticeText

            onOverviewRequested: root.toggleOverview(barSurface.outputName)
            onLauncherRequested: outputName => {
                root.overviewScreen = null;
                launcherRequest.toggle(outputName);
            }
            onNetworkSettingsRequested: section => root.openSettings(
                section ? "settings.network." + section : "settings.network", section)
            onControlSettingsRequested: (route, section) => root.openSettings(route, section)
            onBarSettingsRequested: root.openSettings("settings.bar")
            onNightLightSettingsRequested: root.openSettings("settings.appearance.night-light", "night-light")
            onInputSettingsRequested: root.openSettings("settings.input")
            onBluetoothSettingsRequested: root.openSettings("settings.bluetooth")
            onPowerSettingsRequested: instanceId => root.openSettings("settings.power", "", instanceId)
            onTimeSettingsRequested: root.openSettings("settings.time")
            onLockPrivacyRequested: root.openSettings(
                "settings.lock-login.notification-privacy", "notification-privacy")
        }
        BarRevealSurface { bar: barSurface }
    }

    Variants {
        id: bars
        model: root.barScreens
        BarOutput {}
    }
}
