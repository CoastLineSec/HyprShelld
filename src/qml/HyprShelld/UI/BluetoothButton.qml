pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import "BluetoothSelection.js" as Selection

AbstractButton {
    id: root
    property var bluetooth: null
    property var displaySettings: ({})
    property string preferredAddress: ""
    property string edge: "top"
    property bool selected: false
    readonly property var adapters: bluetooth?.adapters ?? []
    readonly property var adapter: Selection.findAdapter(adapters, preferredAddress)
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property bool stackedReadout: face.column
    readonly property bool powered: !!bluetooth?.available && adapter?.powerKnown === true && adapter.powered && !adapter.blocked
    readonly property bool current: powered && bluetooth.readoutAdapter === adapter.address
    readonly property var connections: current ? (bluetooth.connectedDevices ?? []) : []
    readonly property var batteries: displaySettings.display !== "battery" ? []
        : connections.filter(row => Number.isInteger(row.batteryPercentage)
            && row.batteryPercentage >= 0 && row.batteryPercentage <= 100)
            .sort((a, b) => a.batteryPercentage - b.batteryPercentage)
    readonly property var percentages: batteries.slice(0, 3).map(row => percentage(row))
    readonly property string readout: !current ? "" : displaySettings.display === "count"
        ? connections.length.toLocaleString(Qt.locale(), "f", 0) : percentages.join(" · ")

    function percentage(row): string {
        return qsTr("%1%").arg(row.batteryPercentage.toLocaleString(Qt.locale(), "f", 0));
    }

    readonly property string adapterStatus: {
        if (bluetooth?.loading && !adapter) return qsTr("Checking Bluetooth…");
        if (!bluetooth?.available) return qsTr("Bluetooth service unavailable");
        if (!adapter) return bluetooth.error ? qsTr("Bluetooth status unavailable") : qsTr("No Bluetooth adapters found");
        const name = Selection.label(adapter, adapters);
        if (adapter.discoverable === true) return qsTr("%1 · Discoverable").arg(name);
        if (adapter.blocked) return qsTr("%1 · Blocked").arg(name);
        if (!adapter.powerKnown) return qsTr("%1 · Power unknown").arg(name);
        return adapter.powered ? qsTr("%1 · On").arg(name) : qsTr("%1 · Off").arg(name);
    }
    readonly property string summary: {
        if (!current) return adapterStatus;
        if (displaySettings.display === "count")
            return adapterStatus + "\n" + (connections.length === 1 ? qsTr("1 connected device")
                : qsTr("%1 connected devices").arg(readout));
        if (displaySettings.display !== "battery") return adapterStatus;
        if (!batteries.length) return adapterStatus + "\n" + qsTr("No battery levels reported");
        const lines = batteries.slice(0, 3).map(row => qsTr("%1 · %2").arg(Selection.label(row, connections)).arg(percentage(row)));
        if (batteries.length > 3) lines.push(qsTr("+%1 more").arg(batteries.length - 3));
        return adapterStatus + "\n" + lines.join("\n");
    }

    objectName: "bluetoothButton"
    padding: 0
    implicitWidth: !face.showsValue || vertical ? 40 : Math.max(40, Math.ceil(face.width) + 12)
    implicitHeight: !face.showsValue || !vertical ? 40 : Math.max(40, Math.ceil(face.height) + 6)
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
        height: face.showsValue && (root.vertical || face.column) ? parent.height : Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline
    }
    contentItem: Item {
        BarIconReadout {
            id: face
            prefix: "bluetooth"
            settings: root.displaySettings
            vertical: root.vertical
            availableWidth: root.width
            availableHeight: root.height
            plainIconSize: 20
            valueText: root.readout
            referenceText: root.displaySettings.display === "count" ? "00"
                : root.percentages.map(() => qsTr("100%")).join(" · ")
            narrowText: root.percentages.length > 1 ? root.percentages.join("\n") : valueText
            preferLineBreaks: root.percentages.length > 1
            icons: BluetoothIcon {
                anchors.centerIn: parent
                scale: face.iconSize / 20
                powered: root.powered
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
