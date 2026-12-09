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
    property bool lifecycleBlocked: false
    property bool confirmedClose: false
    readonly property bool unsavedChanges: view.unsavedChanges
    width: 1160
    height: 850
    minimumWidth: 480
    minimumHeight: 480
    visible: true
    title: qsTr("Calendard")
    color: ShellTheme.canvas
    font.family: ShellTheme.fontFamily
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    palette.window: ShellTheme.canvas
    palette.windowText: ShellTheme.onSurface
    palette.base: ShellTheme.card
    palette.text: ShellTheme.onSurface
    palette.button: ShellTheme.floating
    palette.buttonText: ShellTheme.onSurface
    palette.highlight: ShellTheme.primary
    palette.highlightedText: ShellTheme.primaryForeground
    palette.placeholderText: ShellTheme.onSurfaceMuted
    palette.mid: ShellTheme.outline
    palette.dark: ShellTheme.outlineStrong
    palette.light: ShellTheme.floating
    palette.disabled.text: ShellTheme.onSurfaceDisabled
    palette.disabled.buttonText: ShellTheme.onSurfaceDisabled
    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ShellTime; property: "preferenceProvider"; value: ConfigClient }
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
