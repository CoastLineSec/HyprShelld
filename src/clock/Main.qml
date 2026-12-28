pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root

    property bool lifecycleBlocked: false
    readonly property bool unsavedChanges: ClockClient.busy
    property bool closePending: false

    // A close immediately after Start must not drop a queued command.
    onClosing: event => {
        if (unsavedChanges) {
            event.accepted = false;
            closePending = true;
        }
    }
    onUnsavedChangesChanged: {
        if (!unsavedChanges && closePending) {
            closePending = false;
            if (ClockClient.available && !ClockClient.error)
                Qt.callLater(root.close);
        }
    }

    title: qsTr("Clock")
    flags: Qt.Window | Qt.FramelessWindowHint
    minimumWidth: 380
    minimumHeight: 390
    width: Math.max(minimumWidth, Math.min(816, Screen.desktopAvailableWidth - 80))
    height: Math.max(minimumHeight, Math.min(528, Screen.desktopAvailableHeight - 80))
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

    WorldClock { id: cities }

    ClockView {
        world: cities
        weather: WeatherClient
        anchors.fill: parent
        enabled: !root.lifecycleBlocked && !root.closePending
        clock: ClockClient
        Component.onCompleted: ClockClient.subscribe()
        Component.onDestruction: ClockClient.unsubscribe()
    }
}
