pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root
    required property var calculator
    property bool lifecycleBlocked: false
    readonly property bool unsavedChanges: false

    title: qsTr("Calculator")
    minimumWidth: 352
    minimumHeight: 472
    width: Math.max(minimumWidth, Math.min(448, Screen.desktopAvailableWidth - 64))
    height: Math.max(minimumHeight, Math.min(576, Screen.desktopAvailableHeight - 64))
    visible: true
    color: ShellTheme.canvas
    palette: ShellPalette {}
    font.family: ShellTheme.fontFamily
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding {
        target: ControlMetrics
        property: "animationsEnabled"
        value: CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
    }

    StandardPage {
        anchors.fill: parent
        anchors.margins: 12
        enabled: !root.lifecycleBlocked
        calculator: root.calculator
    }
}
