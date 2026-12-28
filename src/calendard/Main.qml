pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root
    required property var calendar
    required property var preferences
    property alias requestedDate: view.requestedDate
    property alias requestedMailEvent: view.requestedMailEvent
    readonly property bool mailEventPending: !!view.requestedMailEvent?.mailKey
    property bool lifecycleBlocked: false
    property bool confirmedClose: false
    readonly property bool unsavedChanges: view.unsavedChanges
    width: 1160
    height: 850
    minimumWidth: 480
    minimumHeight: 480
    visible: true
    title: qsTr("Calendard")
    flags: Qt.Window | Qt.FramelessWindowHint
    color: ShellTheme.canvas
    font.family: ShellTheme.fontFamily
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    palette: ShellPalette {}
    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ShellTime; property: "preferenceProvider"; value: ConfigClient }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding {
        target: ControlMetrics
        property: "animationsEnabled"
        value: CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
    }
    CalendarView {
        id: view
        anchors.fill: parent
        calendar: root.calendar
        preferences: root.preferences
        lifecycleBlocked: root.lifecycleBlocked
        onCloseRequested: { root.confirmedClose = true; root.close(); }
    }
    onClosing: close => { close.accepted = confirmedClose || view.requestClose(); }
}
