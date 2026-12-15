pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

AbstractButton {
    id: root

    property var keyboard: null
    property var displaySettings: KeyboardLayoutWidgetSettings.defaults
    readonly property string selector: displaySettings.keyboard ?? ""
    readonly property string deviceName: selector || keyboard?.device || ""
    property string edge: "top"
    property bool selected: false
    property bool switching: false
    property string error: ""
    signal layoutRequested(int index)
    signal menuRequested()

    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property bool withIcon: ["icon", "icon-code"].includes(displaySettings.display)
    readonly property bool available: keyboard?.available === true
    readonly property bool canCycle: available && keyboard.index >= 0 && keyboard.layouts.length > 1
    readonly property bool showCaps: displaySettings.showCapsLock && keyboard?.capsLock === true
    readonly property bool showNum: displaySettings.showNumLock && keyboard?.numLock === true
    readonly property string code: {
        if (!available || !keyboard.code)
            return "—";
        const duplicate = keyboard.layouts.some((item, i) => i !== keyboard.index && item.code === keyboard.code);
        return duplicate ? keyboard.code + "·" + (keyboard.index + 1) : keyboard.code;
    }
    readonly property string label: displaySettings.display === "name" && !vertical ? keyboard?.name || code : code
    readonly property string summary: {
        const lines = [keyboard?.name || qsTr("Keyboard layout unavailable")];
        if (deviceName) lines.push(deviceName);
        if (error && error !== lines[0])
            lines.push(error);
        if (showCaps) lines.push(qsTr("Caps Lock is on"));
        if (showNum) lines.push(qsTr("Num Lock is on"));
        if (canCycle) lines.push(qsTr("Click to cycle layouts"));
        lines.push(qsTr("Right-click for keyboard layouts"));
        return lines.join("\n");
    }

    objectName: "keyboardLayoutButton"
    padding: 0
    hoverEnabled: true
    implicitWidth: vertical ? 40 : Math.max(40, face.implicitWidth + 14)
    implicitHeight: vertical ? Math.max(40, face.implicitHeight + 10) : 40
    text: qsTr("Keyboard Layout")
    Accessible.name: selector ? qsTr("Keyboard Layout for %1").arg(selector) : text
    Accessible.description: summary
    Accessible.ignored: !enabled
    onClicked: {
        if (!enabled || switching)
            return;
        if (!canCycle || selected)
            menuRequested();
        else
            layoutRequested((keyboard.index + 1) % keyboard.layouts.length);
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

    component LockBadge: Rectangle {
        id: badge
        required property string symbol
        width: 16
        height: 17
        radius: 4
        color: ShellTheme.primary
        Text {
            anchors.centerIn: parent
            text: badge.symbol
            font.family: ShellTheme.fontFamily
            font.pixelSize: 11
            font.bold: true
            color: ShellTheme.primaryForeground
            Accessible.ignored: true
        }
    }

    contentItem: Item {
        Grid {
            id: face
            anchors.centerIn: parent
            columns: root.vertical ? 1 : 3
            horizontalItemAlignment: Grid.AlignHCenter
            verticalItemAlignment: Grid.AlignVCenter
            spacing: root.vertical ? 3 : 6
            scale: Math.min(1, root.width / Math.max(1, width), root.height / Math.max(1, height))

            Shape {
                objectName: "keyboardLayoutIcon"
                visible: root.withIcon
                width: 20
                height: 18
                ShapePath {
                    strokeColor: root.available ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                    strokeWidth: 1.5
                    capStyle: ShapePath.RoundCap
                    fillColor: "transparent"
                    PathSvg {
                        path: "M3 2H17Q19 2 19 4V14Q19 16 17 16H3Q1 16 1 14V4Q1 2 3 2Z M4 6h.5 M8 6h.5 M12 6h.5 M16 6h.5 M4 9h.5 M8 9h.5 M12 9h.5 M16 9h.5 M6 12h8"
                    }
                }
            }
            Text {
                objectName: "keyboardLayoutLabel"
                visible: root.displaySettings.display !== "icon"
                text: root.label
                textFormat: Text.PlainText
                width: Math.min(implicitWidth, root.vertical ? Math.max(1, root.width - 4) : 156)
                font.family: ShellTheme.fontFamily
                font.pixelSize: 14
                font.weight: Font.DemiBold
                fontSizeMode: root.vertical ? Text.HorizontalFit : Text.FixedSize
                minimumPixelSize: 9
                elide: Text.ElideRight
                color: root.available ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                Accessible.ignored: true
            }
            Row {
                visible: root.showCaps || root.showNum
                spacing: 2
                LockBadge { objectName: "keyboardCapsLock"; symbol: "A"; visible: root.showCaps }
                LockBadge { objectName: "keyboardNumLock"; symbol: "1"; visible: root.showNum }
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
