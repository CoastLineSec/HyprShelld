pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

AbstractButton {
    id: choice

    required property int index
    required property Repeater group
    required property string description
    property int rowStep: 1
    readonly property color labelColor: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    readonly property color detailColor: !enabled ? ShellTheme.onSurfaceDisabled
        : SettingsMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    padding: 8
    implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
    hoverEnabled: true
    // Tab visits the confirmed choice. Arrows can focus another option while
    // its request is pending, without changing the service-backed checked state.
    focusPolicy: activeFocus || checked || isFallback() ? Qt.StrongFocus : Qt.ClickFocus
    checkable: false
    Accessible.role: Accessible.RadioButton
    Accessible.name: text
    Accessible.description: description
    Accessible.checkable: true
    Accessible.checked: checked

    // An unavailable or unknown saved value must not strand the entire group.
    function isFallback(): bool {
        for (let i = 0; i < group.count; ++i) {
            const other = group.itemAt(i) as AbstractButton;
            if (other && other.enabled && other.visible && (i < index || other.checked))
                return false;
        }
        return true;
    }

    function moveSelection(offset: int) {
        const count = group.count;
        let next = index;
        for (let step = 1; step < count; ++step) {
            next = (next + offset + count) % count;
            if (next === index)
                return;
            const target = group.itemAt(next) as AbstractButton;
            if (!target || !target.enabled || !target.visible)
                continue;
            target.forceActiveFocus(Qt.TabFocusReason);
            if (!target.checked)
                target.click();
            return;
        }
    }

    Keys.onLeftPressed: moveSelection(mirrored ? 1 : -1)
    Keys.onRightPressed: moveSelection(mirrored ? -1 : 1)
    Keys.onUpPressed: moveSelection(-rowStep)
    Keys.onDownPressed: moveSelection(rowStep)
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: Rectangle {
        radius: ControlMetrics.fieldRadius
        color: choice.down ? ShellTheme.surfacePressed
            : choice.hovered ? ShellTheme.surfaceHover
            : choice.checked && !SettingsMetrics.highContrast
                ? ShellTheme.overlay(ShellTheme.primary, ControlMetrics.fluid ? 0.12 : 0.06, ShellTheme.floating)
                : ShellTheme.floating
        border.width: choice.checked ? 2 : 1
        border.color: SettingsMetrics.highContrast ? ShellTheme.onSurface
            : choice.checked || (choice.hovered && ControlMetrics.precise) ? ShellTheme.primary : ShellTheme.outline

        Rectangle {
            objectName: choice.objectName + "Focus"
            visible: choice.visualFocus
            anchors.fill: parent
            anchors.margins: 4
            radius: Math.max(0, parent.radius - anchors.margins)
            color: "transparent"
            border.width: SettingsMetrics.focusWidth
            border.color: SettingsMetrics.focusColor
        }
    }

    contentItem: ColumnLayout {
        spacing: 2
        Label {
            Layout.fillWidth: true
            text: choice.checked ? qsTr("✓ %1").arg(choice.text) : choice.text
            color: choice.labelColor
            font.pixelSize: 13
            font.weight: choice.checked ? Font.DemiBold : Font.Medium
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
        Label {
            Layout.fillWidth: true
            text: choice.description
            color: choice.detailColor
            font.pixelSize: 11
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
    }
}
