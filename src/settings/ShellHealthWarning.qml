pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    objectName: "shellHealthWarning"

    required property bool coordinatorAvailable
    required property bool coordinatorHealthy
    required property var coordinatorFailedUnits
    property var coordinatorComponentStates: ({})
    property bool restartBusy: false
    property string restartingUnit: ""
    property string restartErrorUnit: ""
    property string restartError: ""

    property bool fallbackActive: false
    property bool fallbackAvailable: false
    property bool fallbackBusy: false
    property string targetState: "unknown"
    property string coordinatorState: "unknown"
    property string configurationState: "unknown"
    property string componentManagerState: "unknown"
    property string compositorState: "unknown"
    property string searchState: "unknown"
    property string colorState: "unknown"
    property string audioState: "unknown"
    property string barState: "unknown"
    property string dockState: "unknown"
    property string trayState: "unknown"
    property bool dockEnabled: false
    property string launcherState: "unknown"
    property string surfaceState: "unknown"

    readonly property var managedUnits: [
        "hyprshelld-bard.service",
        "hyprshelld-dockd.service",
        "hyprshelld-trayd.service",
        "hyprshelld-audiod.service",
        "hyprshelld-launcherd.service",
        "hyprshelld-surfaced.service",
        "hyprshelld-configd.service",
        "hyprshelld-componentd.service",
        "hyprshelld-compositord.service",
        "hyprshelld-searchd.service",
        "hyprshelld-colord.service"
    ]
    readonly property var serviceDetails: {
        const fallbackStates = {
            "hyprshelld-configd.service": configurationState,
            "hyprshelld-componentd.service": componentManagerState,
            "hyprshelld-compositord.service": compositorState,
            "hyprshelld-searchd.service": searchState,
            "hyprshelld-colord.service": colorState,
            "hyprshelld-audiod.service": audioState,
            "hyprshelld-bard.service": barState,
            "hyprshelld-dockd.service": dockState,
            "hyprshelld-trayd.service": trayState,
            "hyprshelld-launcherd.service": launcherState,
            "hyprshelld-surfaced.service": surfaceState
        };
        return managedUnits.map(unit => ({
            unit: unit,
            startAllowed: unit !== "hyprshelld-dockd.service" || root.dockEnabled,
            name: root.friendlyName(unit),
            state: (coordinatorAvailable && !root.targetQuiescing ? coordinatorComponentStates[unit] : "")
                || (fallbackAvailable ? fallbackStates[unit] : "unknown")
        })).filter(row => row.unit !== "hyprshelld-trayd.service"
            || ["active", "activating", "deactivating", "reloading", "failed"].includes(row.state));
    }
    readonly property int stoppedServiceCount: serviceDetails.filter(row =>
        row.startAllowed && row.state === "inactive").length
    readonly property bool targetQuiescing: fallbackAvailable
        && (targetState === "inactive" || targetState === "deactivating")

    readonly property var failedComponentUnits: {
        const units = [];
        if (targetQuiescing)
            return units;
        if (coordinatorAvailable) {
            for (const unitName of coordinatorFailedUnits) {
                if (managedUnits.includes(unitName))
                    units.push(unitName);
            }
            return units;
        }

        if (!fallbackAvailable)
            return units;

        if (coordinatorState === "failed")
            units.push("hyprshelld.service");
        if (configurationState === "failed")
            units.push("hyprshelld-configd.service");
        if (componentManagerState === "failed")
            units.push("hyprshelld-componentd.service");
        if (compositorState === "failed")
            units.push("hyprshelld-compositord.service");
        if (searchState === "failed")
            units.push("hyprshelld-searchd.service");
        if (audioState === "failed")
            units.push("hyprshelld-audiod.service");
        if (colorState === "failed")
            units.push("hyprshelld-colord.service");
        if (dockState === "failed")
            units.push("hyprshelld-dockd.service");
        if (trayState === "failed")
            units.push("hyprshelld-trayd.service");
        if (barState === "failed")
            units.push("hyprshelld-bard.service");
        if (launcherState === "failed")
            units.push("hyprshelld-launcherd.service");
        if (surfaceState === "failed")
            units.push("hyprshelld-surfaced.service");
        return units;
    }
    readonly property int failedComponentCount: failedComponentUnits.length
    readonly property bool hasComponentFailures: failedComponentCount > 0
    readonly property bool warningVisible: targetQuiescing
        || (coordinatorAvailable ? !coordinatorHealthy : fallbackActive)
    readonly property bool errorTone: hasComponentFailures
    readonly property string warningTitle: {
        if (targetQuiescing)
            return targetState === "deactivating"
                ? qsTr("Desktop services are stopping")
                : qsTr("HyprShelld is not running");
        if (hasComponentFailures)
            return failedComponentCount === 1
                ? qsTr("A desktop component needs attention")
                : qsTr("%1 desktop components need attention").arg(failedComponentCount);
        if (fallbackBusy && !fallbackAvailable)
            return qsTr("Checking desktop services");
        if (fallbackAvailable)
            return qsTr("Shell health service unavailable");
        return qsTr("Service status unavailable");
    }
    readonly property string warningDescription: {
        if (targetQuiescing)
            return qsTr("Settings remains available while the desktop services are stopped.");
        if (coordinatorAvailable)
            return qsTr("Automatic recovery stopped after repeated attempts. Use Restart below to try again.");
        if (fallbackBusy && !fallbackAvailable)
            return qsTr("Settings is checking the current service state.");
        if (fallbackAvailable)
            return qsTr("Settings is reading service state directly from systemd. Restart controls will return when the health service reconnects.");
        return qsTr("Settings cannot verify the state of the desktop services right now.");
    }

    signal restartRequested(string unitName)

    function friendlyName(unitName) {
        if (unitName === "hyprshelld.service")
            return qsTr("Shell health");
        if (unitName === "hyprshelld-configd.service")
            return qsTr("Settings service");
        if (unitName === "hyprshelld-componentd.service")
            return qsTr("Component manager");
        if (unitName === "hyprshelld-compositord.service")
            return qsTr("Compositor settings");
        if (unitName === "hyprshelld-searchd.service")
            return qsTr("Searchd");
        if (unitName === "hyprshelld-colord.service")
            return qsTr("Colors");
        if (unitName === "hyprshelld-audiod.service")
            return qsTr("Audio");
        if (unitName === "hyprshelld-bard.service")
            return qsTr("Bar");
        if (unitName === "hyprshelld-dockd.service")
            return qsTr("Dock");
        if (unitName === "hyprshelld-trayd.service")
            return qsTr("System Tray");
        if (unitName === "hyprshelld-launcherd.service")
            return qsTr("Launcher");
        if (unitName === "hyprshelld-surfaced.service")
            return qsTr("Desktop overlays");
        return qsTr("Shell component");
    }

    function componentDescription(unitName) {
        if (unitName === "hyprshelld.service")
            return qsTr("Monitors desktop components and reports persistent failures.");
        if (unitName === "hyprshelld-configd.service")
            return qsTr("Saves and applies desktop settings.");
        if (unitName === "hyprshelld-componentd.service")
            return qsTr("Provides the installed component catalog.");
        if (unitName === "hyprshelld-compositord.service")
            return qsTr("Validates and applies managed compositor configuration.");
        if (unitName === "hyprshelld-searchd.service")
            return qsTr("Provides application launching and local search results.");
        if (unitName === "hyprshelld-colord.service")
            return qsTr("Generates shared palettes from colors and wallpaper images.");
        if (unitName === "hyprshelld-audiod.service")
            return qsTr("Controls speaker volume, microphone gain, mute and device selection.");
        if (unitName === "hyprshelld-bard.service")
            return qsTr("Displays the bar and its widgets on each screen.");
        if (unitName === "hyprshelld-dockd.service")
            return qsTr("Displays the dock on the selected monitors.");
        if (unitName === "hyprshelld-trayd.service")
            return qsTr("Tracks application status icons for the system tray.");
        if (unitName === "hyprshelld-launcherd.service")
            return qsTr("Displays the Full launcher and Search bar.");
        if (unitName === "hyprshelld-surfaced.service")
            return qsTr("Displays volume changes, the color picker and wallpaper transitions.");
        return qsTr("Provides part of the HyprShelld desktop.");
    }

    visible: warningVisible
    horizontalPadding: 12
    verticalPadding: hasComponentFailures ? 12 : 7
    Accessible.role: Accessible.AlertMessage
    Accessible.name: warningTitle
    Accessible.description: warningDescription
    Accessible.ignored: !visible

    background: Rectangle {
        color: root.errorTone ? ShellTheme.errorContainer : ShellTheme.warningContainer
        radius: SettingsMetrics.sectionRadius
        border.color: root.errorTone ? ShellTheme.errorOutline : ShellTheme.warningOutline
    }

    contentItem: ColumnLayout {
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Rectangle {
                Layout.preferredWidth: 18
                Layout.preferredHeight: 18
                radius: 9
                color: root.errorTone ? ShellTheme.error : ShellTheme.warning

                Label {
                    anchors.centerIn: parent
                    text: "!"
                    color: ShellTheme.primaryForeground
                    font.pixelSize: 13
                    font.weight: Font.Bold
                    Accessible.ignored: true
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: root.width >= 680 && !root.hasComponentFailures ? 2 : 1
                rowSpacing: 2
                columnSpacing: 10

                Label {
                    Layout.fillWidth: parent.columns === 1
                    text: root.warningTitle
                    color: root.errorTone ? ShellTheme.errorContainerForeground : ShellTheme.warningContainerForeground
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }

                Label {
                    Layout.fillWidth: true
                    text: root.warningDescription
                    color: root.errorTone ? ShellTheme.errorContainerForeground : ShellTheme.warningContainerForeground
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }
            }
        }

        Repeater {
            model: root.failedComponentUnits

            delegate: Rectangle {
                id: componentRow

                required property string modelData

                Layout.fillWidth: true
                implicitHeight: componentContent.implicitHeight + 20
                radius: 11
                color: Qt.rgba(
                    root.palette.text.r,
                    root.palette.text.g,
                    root.palette.text.b,
                    0.04
                )
                border.color: root.palette.mid

                RowLayout {
                    id: componentContent

                    anchors {
                        fill: parent
                        leftMargin: 13
                        rightMargin: 13
                        topMargin: 10
                        bottomMargin: 10
                    }
                    spacing: 12

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            text: root.friendlyName(componentRow.modelData)
                            color: root.palette.text
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.componentDescription(componentRow.modelData)
                            color: root.palette.placeholderText
                            font.pixelSize: 11
                            wrapMode: Text.Wrap
                        }
                    }

                    ShellButton {
                        id: restartButton

                        objectName: "restartButton-" + componentRow.modelData
                        visible: root.coordinatorAvailable
                        enabled: !root.restartBusy
                        text: root.restartingUnit === componentRow.modelData
                            ? qsTr("Restarting…")
                            : qsTr("Restart")
                        focusPolicy: Qt.StrongFocus
                        Accessible.name: qsTr("Restart %1").arg(
                            root.friendlyName(componentRow.modelData)
                        )
                        onClicked: root.restartRequested(componentRow.modelData)
                        Keys.onReturnPressed: event => {
                            if (restartButton.enabled)
                                restartButton.clicked();
                            event.accepted = true;
                        }
                        Keys.onEnterPressed: event => {
                            if (restartButton.enabled)
                                restartButton.clicked();
                            event.accepted = true;
                        }
                    }

                    Label {
                        visible: !root.coordinatorAvailable
                        text: qsTr("Needs attention")
                        color: ShellTheme.errorContainerForeground
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                }
            }
        }

        Label {
            objectName: "restartError"
            Layout.fillWidth: true
            visible: root.restartError.length > 0
                && (root.restartErrorUnit.length === 0
                    || root.failedComponentUnits.indexOf(
                        root.restartErrorUnit
                    ) >= 0)
            text: root.restartErrorUnit.length > 0
                ? qsTr("%1 could not be restarted. %2")
                    .arg(root.friendlyName(root.restartErrorUnit))
                    .arg(root.restartError)
                : qsTr("Restart could not be requested. %1").arg(
                    root.restartError
                )
            color: ShellTheme.errorContainerForeground
            font.pixelSize: 12
            wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
            Accessible.ignored: !visible
        }
    }
}
