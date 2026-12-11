pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic as Basic

Basic.ComboBox {
    id: control

    readonly property real viewportHeight: Window.height
    spacing: ControlMetrics.precise ? 12 : 9
    palette.buttonText: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    palette.text: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    palette.highlight: ShellTheme.primary
    palette.highlightedText: ShellTheme.primaryForeground

    background: ControlSurface {
        implicitWidth: 140
        pressed: control.down
        hovered: control.hovered
        focused: control.visualFocus || control.popup.visible
        flat: control.flat
    }
    indicator: Rectangle {
        id: arrow
        implicitWidth: ControlMetrics.fluid ? 20 : 17
        implicitHeight: width
        x: control.mirrored ? 7 : control.width - width - 7
        y: (control.height - height) / 2
        radius: width / 2
        color: ControlMetrics.fluid ? ShellTheme.primary : "transparent"
        opacity: control.enabled ? 1 : 0.55
        Rectangle {
            visible: ControlMetrics.precise
            width: 1
            height: parent.height
            x: control.mirrored ? parent.width + 2 : -3
            color: ShellTheme.outline
        }
        component Chevron: Item {
            width: 10
            height: 6
            x: (arrow.width - width) / 2
            Repeater {
                model: 2
                Rectangle {
                    required property int index
                    width: 6
                    height: 1.5
                    radius: 0.75
                    x: index * 3.5
                    y: 2
                    rotation: index === 0 ? 45 : -45
                    color: ControlMetrics.fluid ? ShellTheme.primaryForeground : ShellTheme.onSurface
                }
            }
        }
        Chevron {
            y: (arrow.height - height) / 2 + (ControlMetrics.fluid ? 3 : 0)
            rotation: !ControlMetrics.fluid && control.popup.visible ? 180 : 0
        }
        Chevron {
            visible: ControlMetrics.fluid
            rotation: 180
            y: (arrow.height - height) / 2 - 3
        }
    }
    delegate: ShellItemDelegate {
        id: option
        required property int index
        required property var model
        width: ListView.view.width
        text: model[control.textRole]
        selectedOption: index === control.currentIndex
        highlighted: index === control.highlightedIndex
        hoverEnabled: control.hoverEnabled
        font.weight: selectedOption ? Font.DemiBold : Font.Normal
        horizontalPadding: 10
        verticalPadding: ControlMetrics.precise ? 5 : 8
        leftPadding: !mirrored && !ControlMetrics.structured && width > 85 ? 27 : horizontalPadding
        rightPadding: mirrored && !ControlMetrics.structured && width > 85 ? 27 : horizontalPadding
        Text {
            visible: option.selectedOption && !ControlMetrics.structured && option.width > 85
            x: option.mirrored ? option.width - width - 8 : 8
            anchors.verticalCenter: parent.verticalCenter
            text: "✓"
            color: ShellTheme.primary
            Accessible.ignored: true
        }
    }
    popup: Basic.Popup {
        y: control.height + 3
        width: control.width
        padding: ControlMetrics.precise ? 3 : 5
        margins: 6
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding,
                         Math.max(0, control.viewportHeight - topMargin - bottomMargin))
        font: control.font
        palette: control.palette
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 95 }
        }
        background: Rectangle {
            radius: ControlMetrics.menuRadius
            color: ShellTheme.floating
            border.color: ControlMetrics.precise ? ShellTheme.outlineStrong : ShellTheme.outline
        }
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            Basic.ScrollIndicator.vertical: Basic.ScrollIndicator {}
        }
    }
}
