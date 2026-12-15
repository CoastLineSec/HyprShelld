pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

AbstractButton {
    id: root

    required property var provider
    property var displaySettings: NightLightWidgetSettings.defaults
    property string edge: "top"
    property bool selected: false
    signal menuRequested()

    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property bool available: provider.available && provider.nightLightRoutineSupported && provider.hyprsunsetAvailable
    readonly property bool isOn: available && provider.nightLightEnabled
    readonly property bool writable: enabled && available && !provider.busy
    readonly property bool paused: isOn && provider.nightLightOverride === "pause"
    readonly property bool warm: isOn && provider.nightLightOverride === "warm"
    readonly property string temperature: isOn && provider.nightLightCurrentTemperature > 0
        ? qsTr("%1 K").arg(provider.nightLightCurrentTemperature) : ""
    readonly property string nextChange: {
        if (!isOn || !provider.nightLightAutomatic || !provider.nightLightNextTransition)
            return "";
        const date = new Date(provider.nightLightNextTransition);
        return Number.isFinite(date.getTime()) ? ShellTime.formatDateTime(date, false) : "";
    }
    readonly property string statusText: {
        if (!provider.available || !provider.nightLightRoutineSupported)
            return qsTr("Night Light controls unavailable");
        if (!provider.hyprsunsetAvailable)
            return qsTr("hyprsunset unavailable");
        if (!isOn)
            return qsTr("Off");
        switch (provider.nightLightStatus) {
        case "external-daemon": return qsTr("Managed by another hyprsunset session");
        case "applying": return qsTr("Applying…");
        case "waiting-location": return qsTr("Set your location in Night Light settings");
        case "location-locating": return qsTr("Finding your location…");
        case "location-permission-denied": return qsTr("Location permission denied");
        case "location-unavailable":
        case "location-failed": return qsTr("Location unavailable");
        }
        if (provider.nightLightRuntimeState === "failed" || provider.nightLightStatus === "failed")
            return qsTr("Could not apply Night Light");
        if (paused)
            return qsTr("Paused");
        if (warm)
            return qsTr("Temporary warmth");
        if (!provider.nightLightAutomatic)
            return qsTr("Manual");
        return provider.nightLightScheduleMode === "location" ? qsTr("Sunrise & sunset") : qsTr("By time");
    }
    readonly property string summary: {
        const title = temperature ? qsTr("Night Light · %1").arg(temperature) : qsTr("Night Light");
        const lines = [title, statusText];
        if (nextChange) lines.push(qsTr("Next change · %1").arg(nextChange));
        if (available) lines.push(qsTr("Click to turn Night Light on or off"));
        lines.push(qsTr("Right-click for controls"));
        return lines.join("\n");
    }

    objectName: "nightLightButton"
    padding: 0
    hoverEnabled: true
    implicitWidth: vertical ? 40 : Math.max(40, face.implicitWidth + 14)
    implicitHeight: vertical ? Math.max(40, face.implicitHeight + 10) : 40
    text: qsTr("Night Light")
    Accessible.name: text
    Accessible.description: summary
    Accessible.checkable: true
    Accessible.checked: isOn
    Accessible.ignored: !enabled
    onClicked: {
        if (!enabled)
            return;
        if (!available || selected)
            menuRequested();
        else if (writable)
            provider.setNightLightEnabled(!isOn);
    }
    onPressAndHold: menuRequested()
    Keys.onMenuPressed: menuRequested()
    Keys.onDownPressed: menuRequested()
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: root.menuRequested()
    }

    background: Rectangle {
        anchors.centerIn: parent
        width: parent.width
        height: root.vertical ? parent.height : Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus ? ShellTheme.primary : ShellTheme.outline
    }
    contentItem: Item {
        Grid {
            id: face
            anchors.centerIn: parent
            columns: root.vertical ? 1 : 2
            horizontalItemAlignment: Grid.AlignHCenter
            verticalItemAlignment: Grid.AlignVCenter
            spacing: root.vertical ? 3 : 6
            scale: Math.min(1, root.width / Math.max(1, width), root.height / Math.max(1, height))

            Shape {
                objectName: "nightLightIcon"
                width: 20
                height: 20
                ShapePath {
                    strokeColor: !root.available ? ShellTheme.onSurfaceMuted
                        : root.isOn && !root.paused ? ShellTheme.primary : ShellTheme.onSurface
                    strokeWidth: 1.5
                    joinStyle: ShapePath.RoundJoin
                    fillColor: root.isOn && !root.paused ? ShellTheme.primary : "transparent"
                    PathSvg {
                        path: "M8.6,2 A8.2,8.2 0 1 0 18,11.4 A7.2,7.2 0 0 1 8.6,2 Z"
                    }
                }
            }
            Text {
                objectName: "nightLightTemperature"
                visible: root.displaySettings.display === "icon-temperature"
                text: root.temperature || (root.available && !root.isOn ? qsTr("Off") : "—")
                textFormat: Text.PlainText
                width: Math.min(implicitWidth, root.vertical ? Math.max(1, root.width - 4) : 120)
                font.family: ShellTheme.fontFamily
                font.pixelSize: 14
                font.weight: Font.DemiBold
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 9
                elide: Text.ElideRight
                color: root.isOn ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                Accessible.ignored: true
            }
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.summary
    }
}
