pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

ShellTextField {
    id: field

    readonly property bool hasQuery: length > 0 && !readOnly
    readonly property int leadingInset: width >= 128 ? 38 : 10
    readonly property int trailingInset: hasQuery ? 44 : 12
    implicitWidth: 200
    implicitHeight: Math.max(44, implicitBackgroundHeight, contentHeight + topPadding + bottomPadding)
    // Apply after the base TextField initializes its shorthand padding.
    Binding on leftPadding { value: field.LayoutMirroring.enabled ? field.trailingInset : field.leadingInset }
    Binding on rightPadding { value: field.LayoutMirroring.enabled ? field.leadingInset : field.trailingInset }
    selectByMouse: true
    hoverEnabled: true

    function clearQuery() {
        if (!hasQuery || !enabled)
            return;
        clear();
        // Programmatic clear() does not notify search providers using textEdited.
        textEdited();
        forceActiveFocus(Qt.OtherFocusReason);
    }

    Keys.onEscapePressed: event => {
        event.accepted = hasQuery && !inputMethodComposing;
        if (event.accepted)
            clearQuery();
    }

    background: Rectangle {
        implicitHeight: 44
        radius: ControlMetrics.radius(height)
        color: !field.enabled ? ShellTheme.track
            : ControlMetrics.simple ? ShellTheme.overlay(ShellTheme.onSurface, 0.07, ShellTheme.well)
            : ControlMetrics.fluid && !SettingsMetrics.highContrast
            ? ShellTheme.overlay(ShellTheme.primary, field.activeFocus ? 0.10 : 0.045, ShellTheme.well)
            : ControlMetrics.structured ? ShellTheme.floating : ShellTheme.well
        border.width: field.activeFocus && (!ControlMetrics.structured || SettingsMetrics.highContrast) ? SettingsMetrics.focusWidth
            : ControlMetrics.simple && !SettingsMetrics.highContrast && !field.hovered ? 0 : 1
        border.color: field.activeFocus && !ControlMetrics.structured ? SettingsMetrics.focusColor
            : SettingsMetrics.highContrast ? ShellTheme.onSurface
            : field.hovered || ControlMetrics.precise ? ShellTheme.outlineStrong : ShellTheme.outline

        Behavior on border.color {
            enabled: SettingsMetrics.motionEnabled && !SettingsMetrics.highContrast
            ColorAnimation { duration: SettingsMetrics.feedbackDuration }
        }

        Rectangle {
            visible: ControlMetrics.structured && !SettingsMetrics.highContrast
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 2 * parent.radius
            height: 2
            color: ShellTheme.outlineStrong
            Rectangle {
                anchors.fill: parent
                scale: field.activeFocus ? 1 : 0
                color: SettingsMetrics.focusColor
                Behavior on scale {
                    enabled: SettingsMetrics.motionEnabled
                    NumberAnimation { duration: SettingsMetrics.feedbackDuration; easing.type: SettingsMetrics.easing }
                }
            }
        }
    }

    Item {
        width: 16
        height: 16
        visible: field.leadingInset > 10
        anchors.verticalCenter: parent.verticalCenter
        x: field.LayoutMirroring.enabled ? field.width - width - 13 : 13
        scale: field.activeFocus && ControlMetrics.fluid ? 1.12 : 1
        Behavior on scale {
            enabled: SettingsMetrics.motionEnabled
            NumberAnimation { duration: SettingsMetrics.feedbackDuration; easing.type: SettingsMetrics.easing }
        }
        Rectangle {
            id: lens
            width: 12
            height: 12
            radius: 6
            color: "transparent"
            border.width: 2
            border.color: !field.enabled ? ShellTheme.onSurfaceDisabled
                : SettingsMetrics.highContrast ? ShellTheme.onSurface
                : field.activeFocus ? SettingsMetrics.focusColor : ShellTheme.onSurfaceMuted
        }
        Rectangle {
            x: 9
            y: 12
            width: 8
            height: 2
            radius: 1
            rotation: 45
            color: lens.border.color
        }
    }

    AbstractButton {
        id: reset
        objectName: field.objectName + "Clear"
        visible: field.hasQuery
        x: field.LayoutMirroring.enabled ? 0 : field.width - width
        height: field.height
        width: 44
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        Accessible.name: qsTr("Clear search")
        onClicked: field.clearQuery()

        background: Item {
            Rectangle {
                anchors.centerIn: parent
                width: 24
                height: 24
                radius: ControlMetrics.radius(height)
                color: reset.down ? ShellTheme.surfacePressed : reset.hovered ? ShellTheme.surfaceHover
                    : ControlMetrics.fluid ? ShellTheme.track : "transparent"
                border.width: reset.visualFocus ? SettingsMetrics.focusWidth : 0
                border.color: SettingsMetrics.focusColor
                Repeater {
                    model: 2
                    Rectangle {
                        required property int index
                        anchors.centerIn: parent
                        width: 12
                        height: 2
                        radius: 1
                        rotation: index === 0 ? 45 : -45
                        color: field.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                    }
                }
            }
        }
    }
}
