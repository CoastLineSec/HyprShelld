pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import "BluetoothSelection.js" as Selection

AbstractButton {
    id: root
    property var bluetooth: null
    property string preferredAddress: ""
    property string edge: "top"
    property bool selected: false
    readonly property var adapters: bluetooth?.adapters ?? []
    readonly property var adapter: Selection.findAdapter(adapters, preferredAddress)
    readonly property string summary: {
        if (bluetooth?.loading) return qsTr("Checking Bluetooth…");
        if (!bluetooth?.available) return qsTr("Bluetooth service unavailable");
        if (!adapter) return bluetooth.error ? qsTr("Bluetooth status unavailable") : qsTr("No Bluetooth adapters found");
        const name = Selection.label(adapter, adapters);
        if (adapter.discoverable === true) return qsTr("%1 · Discoverable").arg(name);
        if (adapter.blocked) return qsTr("%1 · Blocked").arg(name);
        if (!adapter.powerKnown) return qsTr("%1 · Power unknown").arg(name);
        return adapter.powered ? qsTr("%1 · On").arg(name) : qsTr("%1 · Off").arg(name);
    }

    objectName: "bluetoothButton"
    implicitWidth: 40
    implicitHeight: 40
    hoverEnabled: true
    text: qsTr("Bluetooth")
    Accessible.name: text
    Accessible.description: summary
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
        BluetoothIcon {
            anchors.centerIn: parent
            powered: root.adapter?.powerKnown === true && root.adapter.powered && !root.adapter.blocked
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.summary
    }
}
