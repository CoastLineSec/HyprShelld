pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: window
    required property var files
    required property var opener
    property bool lifecycleBlocked: false
    property bool confirmedClose: false
    readonly property bool unsavedChanges: view.editing

    title: qsTr("Files")
    width: 1080
    height: 700
    minimumWidth: 360
    minimumHeight: 360
    visible: true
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

    FilesView {
        id: view
        anchors.fill: parent
        files: window.files
        opener: window.opener
        enabled: !window.lifecycleBlocked
    }

    onClosing: close => {
        close.accepted = confirmedClose || (!files.mutating && !opener.busy && !view.editing);
        if (view.editing && !files.mutating)
            view.cancelEdit();
    }
}
