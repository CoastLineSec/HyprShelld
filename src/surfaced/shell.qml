//@ pragma ShellId hyprshelld-surfaced
//@ pragma StateDir $BASE/hyprshelld/surfaced
//@ pragma CacheDir $BASE/hyprshelld/surfaced
//@ pragma DataDir $BASE/hyprshelld/surfaced

pragma ComponentBehavior: Bound

// Quickshell 0.3's Hyprland GlobalShortcut tooling metadata references its
// PostReloadHook base without declaring that cross-module dependency.
// qmllint disable import
import QtQuick
import Quickshell
import Quickshell.Hyprland
import HyprShelld.Client
import HyprShelld.UI

ShellRoot {
    id: root

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ShellTime; property: "preferenceProvider"; value: ConfigClient }

    property string colorPickerOutput: ""
    readonly property var colorPickerScreen: Quickshell.screens.find(screen => screen.name === root.colorPickerOutput) || null
    onColorPickerScreenChanged: {
        if (!root.colorPickerScreen)
            root.colorPickerOutput = "";
    }
    function toggleColorPicker() {
        if (root.colorPickerOutput.length > 0) {
            root.colorPickerOutput = "";
            return;
        }
        if (root.availableOutputNames.includes(root.focusedOutputName))
            root.colorPickerOutput = root.focusedOutputName;
    }
    Loader {
        active: root.colorPickerScreen !== null
        sourceComponent: ColorPickerSurface {
            id: standalonePicker
            modelData: root.colorPickerScreen
            onDismissed: root.colorPickerOutput = ""
            Component.onCompleted: standalonePicker.begin()
        }
    }

    WallpaperTransitionRouter {}
    property bool failureNoticeVisible: false
    property string failureNoticeScreenName: ""
    property string failureNoticeText: ""
    property bool coordinatorFailureLatched: false
    readonly property bool targetQuiescing: shellRuntimeStatus.available
        && (shellRuntimeStatus.targetState === "inactive"
            || shellRuntimeStatus.targetState === "deactivating")
    readonly property int stoppedComponentCount: CoordinatorClient.available
        ? Object.keys(CoordinatorClient.componentStates).filter(unit =>
            unit !== root.surfacedUnitName && CoordinatorClient.componentStates[unit] === "inactive").length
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
    readonly property string surfacedUnitName: "hyprshelld-surfaced.service"
    readonly property string coordinatorUnitName: "hyprshelld.service"
    readonly property var availableOutputNames: {
        const names = [];
        const screens = Quickshell.screens;
        for (let index = 0; index < screens.length; ++index)
            names.push(String(screens[index].name || ""));
        return names.filter(name => name.length > 0);
    }
    readonly property string focusedOutputName:
        Hyprland.focusedMonitor
            ? String(Hyprland.focusedMonitor.name || "")
            : ""

    HyprlandWorkspaceSource {
        id: hyprlandWorkspaceSource

        requestSocketPath: Hyprland.requestSocketPath
        eventSocketPath: Hyprland.eventSocketPath
        onDispatchRequested: command => Hyprland.dispatch(command)
    }

    function containsDisplayableFailure(unitNames) {
        for (let index = 0; index < unitNames.length; ++index) {
            if (unitNames[index] !== root.surfacedUnitName)
                return true;
        }

        return false;
    }

    function firstScreenName() {
        return Quickshell.screens.length > 0
            ? Quickshell.screens[0].name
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

        for (let index = 0; index < Quickshell.screens.length; ++index) {
            if (Quickshell.screens[index].name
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
        if (Quickshell.screens.length === 0) {
            ComponentRuntimeClient.cancelCurrentPlanAuthorization();
            return;
        }
        if (!ComponentRuntimeClient.planCurrent) {
            return;
        }
        ComponentRuntimeClient.authorizeCurrentPlan();
    }

    Component.onCompleted: root.authorizeRuntimePlan()
    Component.onDestruction: {
        LauncherController.endSession();
        SearchdController.endSession();
        ComponentRuntimeClient.cancelCurrentPlanAuthorization();
    }

    LauncherSurfaceRouter {
        id: launcherSurfaceRouter

        availableOutputNames: root.availableOutputNames
        focusedOutputName: root.focusedOutputName
        defaultSurfaceMode: ConfigClient.searchDefaultSurfaceMode

        onOpened: {
            LauncherController.beginSession();
            SearchdController.beginSession();
        }
        onClosed: {
            LauncherController.endSession();
            SearchdController.endSession();
        }
    }

    Binding {
        target: SearchdController
        property: "applicationResultsEnabled"
        value: ConfigClient.searchApplicationResultsEnabled
    }

    // Quickshell exports this through Quickshell.Hyprland at runtime, but its
    // 0.3 tooling metadata does not resolve the re-export for qmllint.
    // qmllint disable unresolved-type
    GlobalShortcut {
        appid: "hyprshelld"
        name: "lock"
        description: qsTr("Lock the session with Hyprlock")
        onPressed: LockClient.requestLock()
    }
    GlobalShortcut {
        appid: "hyprshelld"
        name: "color-picker"
        description: qsTr("Open the color picker")
        onPressed: root.toggleColorPicker()
    }
    GlobalShortcut {
        appid: "hyprshelld"
        name: "launcher"
        description: qsTr("Open the default Searchd interface")

        onPressed: launcherSurfaceRouter.toggle(root.focusedOutputName)
    }

    GlobalShortcut {
        appid: "hyprshelld"
        name: "full-launcher"
        description: qsTr("Open the Searchd Full launcher")

        onPressed: launcherSurfaceRouter.toggleMode(
            root.focusedOutputName,
            "full-launcher"
        )
    }

    GlobalShortcut {
        appid: "hyprshelld"
        name: "search-bar"
        description: qsTr("Open the Searchd Search bar")

        onPressed: launcherSurfaceRouter.toggleMode(
            root.focusedOutputName,
            "search-bar"
        )
    }
    // qmllint enable unresolved-type

    Connections {
        target: LauncherController

        function onActivationAccepted(desktopId, actionId) {
            launcherSurfaceRouter.dismiss("activation-accepted");
        }
    }

    Connections {
        target: SearchdController

        function onActivationAccepted(resultId, resultKind, actionId) {
            launcherSurfaceRouter.dismiss("activation-accepted");
        }
    }

    Connections {
        target: ComponentRuntimeClient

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

    Connections {
        target: Quickshell

        function onScreensChanged() {
            root.reconcileFailureNoticeScreen();
            root.authorizeRuntimePlan();
        }
    }

    Timer {
        id: failureNoticeTimer

        interval: 6000
        repeat: false
        onTriggered: root.dismissFailureNotice()
    }

    Variants {
        model: Quickshell.screens

        BarSurface {
            workspaceSource: hyprlandWorkspaceSource
            shellInnerSpacing: ConfigClient.shellInnerSpacing
            shellOuterSpacing: ConfigClient.shellOuterSpacing
            shellDegraded: root.shellDegraded
            healthSummary: root.healthSummary
            failureNoticeActive: root.failureNoticeVisible
            failureNoticeScreenName: root.failureNoticeScreenName
            failureNoticeText: root.failureNoticeText

            onLauncherRequested: outputName =>
                launcherSurfaceRouter.toggle(outputName)
            onTimeSettingsRequested: Quickshell.execDetached([
                "hyprshelld-settings", "--route", "settings.time"
            ])
        }
    }

    Variants {
        model: Quickshell.screens

        LauncherSurface {
            id: launcherSurface

            presented: launcherSurfaceRouter.presented
                && launcherSurface.outputName
                    === launcherSurfaceRouter.targetOutputName
            surfaceMode: launcherSurfaceRouter.surfaceMode

            onDismissRequested: reason =>
                launcherSurfaceRouter.dismiss(reason)
        }
    }
}
