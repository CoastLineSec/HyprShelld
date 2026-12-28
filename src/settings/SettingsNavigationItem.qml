import QtQuick
import QtQuick.Layouts
import HyprShelld.UI

ShellItemDelegate {
    id: entry

    property string sectionKey: ""
    property color selectionAccent: ShellTheme.appAccent("Settings")
    readonly property bool filled: checked && ControlMetrics.fluid
    readonly property color ink: filled ? ShellTheme.primaryForeground
        : checked && !ControlMetrics.highContrast ? selectionAccent
        : ControlMetrics.structured && !checked && !hovered && !down ? ShellTheme.onBackground
        : ShellTheme.onSurface
    readonly property color detail: filled ? ink : ShellTheme.onSurfaceMuted
    readonly property color accent: filled ? ink : ShellTheme.primary

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    Layout.minimumHeight: SettingsMetrics.navigationHeight
    Layout.preferredHeight: Math.max(implicitContentHeight + topPadding + bottomPadding, SettingsMetrics.navigationHeight)
    leftPadding: mirrored ? 10 : ControlMetrics.precise ? 18 : 12
    rightPadding: mirrored ? (ControlMetrics.precise ? 18 : 12) : 10
    topPadding: 6
    bottomPadding: 6
    checkable: true
    autoExclusive: true
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.PageTab
    Accessible.checked: checked

    background: Rectangle {
        radius: SettingsMetrics.navigationRadius
        color: {
            if (entry.filled)
                return entry.down ? ShellTheme.overlay(entry.ink, 0.14, ShellTheme.primary) : ShellTheme.primary;
            if (entry.down)
                return ShellTheme.surfacePressed;
            if (!entry.checked)
                return entry.hovered ? ShellTheme.surfaceHover : "transparent";
            return ShellTheme.selection(entry.selectionAccent);
        }
        border.width: entry.visualFocus ? ControlMetrics.focusWidth
            : (entry.checked || entry.hovered) && (ControlMetrics.precise || ControlMetrics.highContrast) ? 1 : 0
        border.color: entry.visualFocus && !entry.filled ? ControlMetrics.focusColor
            : entry.visualFocus || ControlMetrics.highContrast ? entry.ink : ShellTheme.primary

        Rectangle {
            visible: entry.checked && ControlMetrics.structured
            x: entry.mirrored ? parent.width - width : 0
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: 22
            radius: 1.5
            color: ShellTheme.primary
        }
    }
}
