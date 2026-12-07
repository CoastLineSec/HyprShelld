pragma ComponentBehavior: Bound

import QtQuick

// The bar lays out each region along its local x axis. Turn just the widget
// back into screen coordinates and report its length along the bar.
Item {
    id: root

    required property Component sourceComponent
    property bool uprightOnSide: false
    property alias active: loader.active

    readonly property Item widget: loader.item as Item
    implicitWidth: !widget ? 0 : uprightOnSide ? widget.implicitHeight : widget.implicitWidth
    implicitHeight: !widget ? 0 : uprightOnSide ? widget.implicitWidth : widget.implicitHeight

    Loader {
        id: loader
        anchors.centerIn: parent
        width: root.uprightOnSide ? root.height : root.width
        height: root.uprightOnSide ? root.width : root.height
        rotation: root.uprightOnSide ? -90 : 0
        sourceComponent: root.sourceComponent
    }
}
