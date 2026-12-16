import QtQuick
import QtQuick.Controls.Basic as Basic
import HyprShelld.UI

Basic.TabButton {
    id: control

    // TabBar moves keyboard focus with OtherFocusReason on arrow presses.
    readonly property bool showFocus: visualFocus || (activeFocus && focusReason === Qt.OtherFocusReason)
    implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
    // Inset the paint only. The whole segment remains a click target.
    topInset: ControlMetrics.structured ? 0 : ControlMetrics.precise ? 1 : 3
    bottomInset: topInset
    leftInset: topInset
    rightInset: topInset
    font.weight: checked ? Font.DemiBold : Font.Normal
    palette.brightText: !enabled ? ShellTheme.onSurfaceDisabled
        : SettingsMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
    palette.windowText: !enabled ? ShellTheme.onSurfaceDisabled
        : ControlMetrics.precise && !SettingsMetrics.highContrast ? ShellTheme.accentText : ShellTheme.onSurface

    background: Rectangle {
        radius: Math.max(0, ControlMetrics.radius(control.height) - control.topInset)
        color: {
            if (control.down)
                return ShellTheme.surfacePressed;
            if (!control.checked || ControlMetrics.structured)
                return control.hovered ? ShellTheme.surfaceHover : "transparent";
            if (ControlMetrics.precise)
                return Qt.alpha(ShellTheme.primary, 0.13);
            if (ControlMetrics.fluid && !SettingsMetrics.highContrast)
                return Qt.tint(ShellTheme.floating, Qt.rgba(1, 1, 1, ShellTheme.isLight ? 0.67 : 0.07));
            return ShellTheme.floating;
        }
        border.width: control.showFocus ? SettingsMetrics.focusWidth
            : control.checked && (ControlMetrics.fluid || ControlMetrics.precise || SettingsMetrics.highContrast) ? 1 : 0
        border.color: control.showFocus ? SettingsMetrics.focusColor
            : SettingsMetrics.highContrast ? ShellTheme.onSurface
            : ControlMetrics.precise ? ShellTheme.primary : Qt.alpha(ShellTheme.onSurface, 0.13)

        Rectangle {
            objectName: "tabUnderline"
            visible: control.checked && ControlMetrics.structured
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            width: parent.width
            height: 3
            radius: height / 2
            color: ShellTheme.primary
        }
    }
}
