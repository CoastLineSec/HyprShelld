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
