pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: root

    required property var network
    property string edge: "top"
    property bool selected: false
    readonly property string summary: glyph.connected && network?.connectionName
        ? qsTr("%1 · %2").arg(glyph.statusText).arg(network.connectionName) : glyph.statusText

    objectName: "networkButton"
    implicitWidth: 40
    implicitHeight: 40
    padding: 0
    hoverEnabled: true
    text: qsTr("Network")
    Accessible.name: text
    Accessible.description: enabled ? summary : ""
    Accessible.ignored: !enabled
    Accessible.checkable: true
    Accessible.checked: selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: Rectangle {
        anchors.centerIn: parent
        width: parent.width
        height: Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline
    }
    contentItem: Item {
        NetworkIcon {
            id: glyph
            anchors.centerIn: parent
            scale: 0.8
            kind: root.network?.kind ?? "unavailable"
            strength: root.network?.strength ?? -1
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.summary
    }
}
