import QtQuick
import QtQuick.Templates as T

Rectangle {
    id: mark

    required property T.AbstractButton control
    property bool radio: false
    property bool partial: false
    readonly property bool selected: control.checked || partial
    readonly property bool filled: selected && !radio && !ControlMetrics.precise

    implicitWidth: ControlMetrics.precise ? 17 : ControlMetrics.fluid ? 20 : 19
    implicitHeight: implicitWidth
    x: !control.text ? (control.width - width) / 2
        : control.mirrored ? control.width - control.rightPadding - width : control.leftPadding
    y: control.topPadding + (control.availableHeight - height) / 2
    opacity: control.enabled ? 1 : 0.5
    radius: radio ? width / 2 : ControlMetrics.fieldRadius * 0.5
    color: filled ? ShellTheme.primary : control.down ? ShellTheme.surfacePressed : ShellTheme.well
    border.color: selected || control.hovered ? ShellTheme.primary : ShellTheme.onSurfaceMuted
    border.width: radio && selected && !ControlMetrics.precise ? 2 : 1

    Rectangle {
        anchors.fill: parent
        anchors.margins: -3
        visible: mark.control.visualFocus
        radius: mark.radius + 3
        color: "transparent"
        border.width: 2
        border.color: ShellTheme.primary
    }
    Rectangle {
        visible: mark.selected && (mark.radio || mark.partial)
        anchors.centerIn: parent
        width: parent.width * 0.53
        height: mark.partial ? 2 : width
        radius: height / 2
        color: mark.filled ? ShellTheme.primaryForeground : ShellTheme.primary
    }
    Text {
        visible: mark.selected && !mark.radio && !mark.partial
        anchors.centerIn: parent
        text: "✓"
        font.pixelSize: parent.width - 4
        font.bold: true
        color: mark.filled ? ShellTheme.primaryForeground : ShellTheme.primary
        Accessible.ignored: true
    }
}
