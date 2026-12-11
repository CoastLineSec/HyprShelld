pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root

    required property var items
    property var client
    property var iconResolver
    property string edge: "top"
    property bool interactive: true
    property bool keyboardNavigationEnabled: false
    property Item selectedTrigger
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property int cell: FrameGeometry.trayCellSize
    readonly property int maximumIcons: 10
    readonly property int preferredLength: Math.min(items.length, maximumIcons + 1) * cell
    readonly property int capacity: Math.max(1, Math.min(maximumIcons + 1, Math.floor((vertical ? height : width) / cell)))
    readonly property bool overflowing: items.length > Math.min(capacity, maximumIcons)
    readonly property int directCount: overflowing ? capacity - 1 : items.length

    signal panelRequested(Item trigger)
    signal activated(Item trigger)

    objectName: "systemTrayWidget"
    implicitWidth: vertical ? cell : preferredLength
    implicitHeight: vertical ? preferredLength : cell
    visible: width > 0 && height > 0 && items.length > 0
    enabled: interactive
    clip: true

    component Cell: TrayButton {
        id: button
        required property int position
        x: root.vertical ? 0 : position * root.cell
        y: root.vertical ? position * root.cell : 0
        width: root.vertical ? root.width : Math.min(root.cell, root.width)
        height: root.vertical ? Math.min(root.cell, root.height) : root.height
        edge: root.edge
        client: root.client
        iconResolver: root.iconResolver
        focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
        selected: root.selectedTrigger === button
        onPanelRequested: root.panelRequested(button)
        onActivated: root.activated(button)
    }

    Cell {
        position: 0
        visible: root.overflowing
        entry: null
        overflow: true
        overflowItems: visible ? Array.from(root.items).slice(root.directCount) : []
    }
    // Keep anchors alive across metadata updates, including frequent icon changes.
    Repeater {
        model: root.directCount
        Cell {
            required property int index
            position: index + (root.overflowing ? 1 : 0)
            entry: root.items[index] ?? null
        }
    }
}
