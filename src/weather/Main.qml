pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root

    required property var weather
    property alias requestedHour: view.requestedHour
    property alias page: view.page
    property alias settingsOpen: view.settingsOpen
    property bool lifecycleBlocked: false
    readonly property bool unsavedChanges: false

    function openSettings() { view.settingsOpen = true; }
    function requestClose(): bool { return true; }

    title: qsTr("Weather")
    flags: Qt.Window | Qt.FramelessWindowHint
    width: Math.max(minimumWidth, Math.min(944, Screen.desktopAvailableWidth - 80))
    height: Math.max(minimumHeight, Math.min(622, Screen.desktopAvailableHeight - 80))
    minimumWidth: 380
    minimumHeight: 390
    visible: true
    color: ShellTheme.canvas
    palette: ShellPalette {}
    font.family: ShellTheme.fontFamily
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ShellTime; property: "preferenceProvider"; value: ConfigClient }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding {
        target: ControlMetrics
        property: "animationsEnabled"
        value: CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
    }

    MapEngine { id: mapService }
    WeatherView {
        id: view
        anchors.fill: parent
        enabled: !root.lifecycleBlocked
        weather: root.weather
        mapEngine: mapService
    }
}
