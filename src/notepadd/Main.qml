pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root

    required property var tabs
    property bool lifecycleBlocked: false
    property bool confirmedClose: false
    readonly property bool unsavedChanges: tabs.modified || view.imageOperationPending
    readonly property bool dialogOpen: view.dialogOpen

    title: (tabs.current.modified ? "● " : "") + tabs.current.title + " — Notepadd"
    flags: Qt.Window | Qt.FramelessWindowHint
    header: ShellAppHeader {
        appId: "Notepadd"
        ShellAction {
            glyph: "search"
            hint: qsTr("Search notes (Ctrl+Shift+F)")
            visible: root.width >= 590
            enabled: view.enabled && !view.dialogOpen
            onClicked: view.showNotes(true)
        }
        ShellAction {
            objectName: "noteMore"
            glyph: "ellipsis"
            hint: qsTr("More actions")
            enabled: view.enabled && !view.dialogOpen
            onClicked: view.more(this)
        }
        ShellAction {
            glyph: "square-pen"
            accent: ShellTheme.appAccent("Notepadd")
            text: root.width >= 470 ? qsTr("New note") : ""
            hint: qsTr("New note (Ctrl+Shift+N)")
            enabled: view.enabled && !view.dialogOpen && !view.imageOperationPending
            onClicked: view.newNote(false)
        }
    }

    width: 960
    height: 680
    minimumWidth: 420
    minimumHeight: 340
    visible: true
    color: ShellTheme.canvas
    font.family: ShellTheme.fontFamily
    palette: ShellPalette {}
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

    function openFile(url: url): bool { return view.openFile(url); }
    function openScratchPad(saveAs: bool): bool { return view.openScratchPad(saveAs); }
    onClosing: close => { close.accepted = confirmedClose || view.requestClose(); }

    EditorView {
        id: view
        anchors.fill: parent
        enabled: !root.lifecycleBlocked
        tabs: root.tabs
        onCloseRequested: {
            root.confirmedClose = true;
            root.close();
        }
    }
}
