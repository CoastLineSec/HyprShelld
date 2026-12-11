pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

AbstractButton {
    id: root

    required property var entry
    required property var client
    property var iconResolver
    property string edge: "top"
    property bool selected: false
    property bool overflow: false
    property var overflowItems: []
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property string token: entry?.token || ""
    readonly property string hint: entry?.toolTip || text
    readonly property bool attention: overflow
        ? overflowItems.some(row => row.status === "NeedsAttention")
        : entry?.status === "NeedsAttention"

    readonly property bool showingOverflow: overflow && !client?.menuToken
    readonly property int stripLength: Math.min(10, overflowItems.length) * 36 + 20
    readonly property int panelWidth: showingOverflow ? (vertical ? 56 : stripLength) : 294
    readonly property int panelHeight: showingOverflow ? (vertical ? stripLength : 56)
        : Math.min(420, Math.max(132, 58 + (client?.menuEntries || []).reduce(
            (height, row) => height + (row.separator ? 9 : 34), 0)))

    signal panelRequested()
    signal activated()

    function invoke(context: bool) {
        if (!enabled || !client)
            return;
        if (overflow || ((context || entry?.menuOnly) && entry?.hasMenu)) {
            panelRequested();
            return;
        }
        const point = mapToGlobal(width / 2, height / 2);
        const x = Math.round(point.x);
        const y = Math.round(point.y);
        if (context || entry?.menuOnly ? client.contextMenu(token, x, y) : client.activate(token, x, y))
            activated();
    }

    objectName: overflow ? "trayOverflow" : "trayButton-" + token
    implicitWidth: FrameGeometry.trayCellSize
    implicitHeight: implicitWidth
    hoverEnabled: true
    text: overflow ? qsTr("More tray icons") : entry?.title || entry?.id || qsTr("Application")
    Accessible.name: text
    Accessible.description: attention ? qsTr("Needs attention. %1").arg(hint) : hint
    Accessible.ignored: !enabled
    // A registration can disappear while the pointer is held over a slot.
    property string pressedToken: ""
    onPressed: pressedToken = token
    onClicked: { if (pressedToken === token) invoke(false); }
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    Keys.onMenuPressed: invoke(true)
    TapHandler {
        acceptedButtons: Qt.RightButton
        property string pressedToken: ""
        onPressedChanged: { if (pressed) pressedToken = root.token; }
        onTapped: { if (pressedToken === root.token) root.invoke(true); }
    }

    background: Rectangle {
        anchors.centerIn: parent
        width: Math.min(32, parent.width)
        height: Math.min(32, parent.height)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || !root.selected ? ShellTheme.primary : ShellTheme.outline
    }

    contentItem: Item {
        Shape {
            anchors.centerIn: parent
            width: 16
            height: 16
            visible: root.overflow
            rotation: root.edge === "top" ? 0 : root.edge === "bottom" ? 180 : root.edge === "left" ? -90 : 90
            ShapePath {
                strokeColor: ShellTheme.onSurface
                strokeWidth: 1.9
                fillColor: "transparent"
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.RoundCap
                PathSvg { path: "M3,6 L8,11 L13,6" }
            }
        }
        Image {
            id: themed
            anchors.centerIn: parent
            width: 19
            height: 19
            sourceSize: Qt.size(24, 24)
            source: root.entry?.iconName && root.iconResolver ? root.iconResolver(root.entry.iconName) : ""
            fillMode: Image.PreserveAspectFit
        }
        Image {
            id: pixmap
            anchors.centerIn: parent
            width: themed.width
            height: themed.height
            source: themed.status !== Image.Ready ? root.entry?.iconSource || "" : ""
            sourceSize: Qt.size(24, 24)
            cache: false
            fillMode: Image.PreserveAspectFit
        }
        Text {
            anchors.centerIn: parent
            visible: !root.overflow && themed.status !== Image.Ready && pixmap.status !== Image.Ready
            text: Array.from(root.text.trim())[0]?.toUpperCase() || "?"
            textFormat: Text.PlainText
            font.family: ShellTheme.fontFamily
            font.pixelSize: 15
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
        }
        Rectangle {
            objectName: "trayAttention"
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: 8
            anchors.verticalCenterOffset: -8
            visible: root.attention
            width: 8
            height: 8
            radius: 4
            color: ShellTheme.primary
            border.width: 1
            border.color: ShellTheme.card
        }
    }

    ToolTip {
        id: tip
        parent: root
        popupType: Popup.Window
        delay: 500
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.hint
        horizontalPadding: 12
        verticalPadding: 8
        width: Math.min(344, implicitWidth)
        background: Rectangle {
            color: ShellTheme.floating
            radius: ControlMetrics.radius(height)
            border.width: 1
            border.color: ShellTheme.outline
        }
        x: root.vertical ? (root.edge === "left" ? root.width + 4 : -implicitWidth - 4) : (root.width - implicitWidth) / 2
        y: root.vertical ? (root.height - implicitHeight) / 2 : (root.edge === "top" ? root.height + 4 : -implicitHeight - 4)
        contentItem: Text {
            text: tip.text
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            font.family: ShellTheme.fontFamily
            font.pixelSize: 13
            maximumLineCount: 5
            wrapMode: Text.Wrap
            elide: Text.ElideRight
        }
    }
}
