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
        scale: SettingsMetrics.active && ControlMetrics.fluid && control.popup.visible ? 1.12 : 1
        Behavior on scale {
            enabled: SettingsMetrics.motionEnabled
            NumberAnimation { duration: SettingsMetrics.feedbackDuration; easing.type: SettingsMetrics.easing }
        }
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
            Behavior on rotation {
                enabled: SettingsMetrics.motionEnabled
                NumberAnimation { duration: SettingsMetrics.feedbackDuration; easing.type: SettingsMetrics.easing }
            }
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
        readonly property bool filled: SettingsMetrics.active && selectedOption && ControlMetrics.fluid
        readonly property bool pointed: highlighted || hovered || visualFocus
        readonly property color foreground: !enabled ? ShellTheme.onSurfaceDisabled
            : filled ? ShellTheme.primaryForeground : ShellTheme.onSurface

        palette.text: foreground
        palette.highlightedText: foreground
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
            color: option.filled ? ShellTheme.primaryForeground : ShellTheme.primary
            Accessible.ignored: true
        }

        // Switching the delegate itself during startup can reset the current index.
        Binding {
            target: option
            property: "background"
            when: SettingsMetrics.active
            value: Rectangle {
                implicitHeight: ControlMetrics.precise ? 40 : 44
                radius: ControlMetrics.radius(height)
                color: {
                    if (option.filled)
                        return ShellTheme.primary;
                    if (option.down)
                        return ShellTheme.surfacePressed;
                    if (option.selectedOption)
                        return ShellTheme.overlay(ShellTheme.primary, 0.14, ShellTheme.floating);
                    return option.pointed ? Qt.alpha(ShellTheme.onSurface, 0.09) : "transparent";
                }
                border.width: option.highlighted || option.visualFocus ? SettingsMetrics.focusWidth
                    : option.pointed && SettingsMetrics.highContrast ? 2
                    : option.pointed || (option.selectedOption && ControlMetrics.precise) ? 1 : 0
                border.color: SettingsMetrics.highContrast || option.filled ? option.foreground
                    : option.highlighted || option.visualFocus ? SettingsMetrics.focusColor
                    : ControlMetrics.precise && option.selectedOption ? ShellTheme.primary : Qt.alpha(ShellTheme.onSurface, 0.2)

                Rectangle {
                    visible: option.selectedOption && ControlMetrics.structured
                    x: option.mirrored ? parent.width - width : 0
                    anchors.verticalCenter: parent.verticalCenter
                    width: 3
                    height: parent.height / 2
                    radius: 1.5
                    color: ShellTheme.primary
                }
            }
        }
    }

    popup: Basic.Popup {
        id: menu
        y: control.height + 3
        width: control.width
        padding: ControlMetrics.precise ? 3 : 5
        leftPadding: padding + (scrollBar.visible && control.mirrored ? scrollBar.width : 0)
        rightPadding: padding + (scrollBar.visible && !control.mirrored ? scrollBar.width : 0)
        margins: 6
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding,
                         Math.max(0, control.viewportHeight - topMargin - bottomMargin))
        font: control.font
        palette: control.palette
        enter: SettingsPopupEnter {}
        background: Rectangle {
            radius: ControlMetrics.menuRadius
            color: ShellTheme.floating
            border.color: SettingsMetrics.active && SettingsMetrics.highContrast ? ShellTheme.onSurface
                : ControlMetrics.precise ? ShellTheme.outlineStrong
                : SettingsMetrics.active ? Qt.alpha(ShellTheme.onSurface, 0.16) : ShellTheme.outline
            gradient: SettingsMetrics.active && ControlMetrics.fluid && !SettingsMetrics.highContrast ? tint : null
            Gradient {
                id: tint
                GradientStop { position: 0; color: ShellTheme.overlay(ShellTheme.primary, 0.10, ShellTheme.floating) }
                GradientStop { position: 1; color: ShellTheme.floating }
            }
        }
        contentItem: ListView {
            clip: true
            LayoutMirroring.enabled: SettingsMetrics.active ? control.mirrored : undefined
            LayoutMirroring.childrenInherit: SettingsMetrics.active
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            Basic.ScrollIndicator.vertical: Basic.ScrollIndicator { visible: !SettingsMetrics.active }
            Basic.ScrollBar.vertical: SettingsScrollBar {
                id: scrollBar
                parent: menu.background
                height: menu.availableHeight
                x: control.mirrored ? menu.padding : menu.width - width - menu.padding
                y: menu.topPadding
                policy: SettingsMetrics.active ? Basic.ScrollBar.AsNeeded : Basic.ScrollBar.AlwaysOff
            }
        }
    }
}
