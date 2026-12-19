pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: window
    required property var files
    required property var opener
    required property var recovery
    required property var library
    required property var details
    required property var actions
    required property var transfers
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

    signal newWindow(string path)
    readonly property bool writing: view.blocked
    function reveal(path, names, properties) { return view.reveal(path, names, properties); }
    FileWorkspace {
        id: view
        anchors.fill: parent
        files: window.files
        opener: window.opener
        recovery: window.recovery
        library: window.library
        details: window.details
        actions: window.actions
        transfers: window.transfers
        enabled: !window.lifecycleBlocked
        onNewWindow: path => window.newWindow(path)
        onCloseWindow: window.close()
    }

    // Keep the launcher alive only until the independent worker claims the job.
    property bool waitingForWorker: false
    onVisibleChanged: if (visible) waitingForWorker = false
    Connections {
        target: window.transfers
        function onLaunchPendingChanged() {
            if (!window.transfers.launchPending && window.waitingForWorker)
                Qt.callLater(() => {
                    if (!window.waitingForWorker || window.transfers.launchPending)
                        return;
                    if (window.transfers.error)
                        window.show();
                    else
                        window.close();
                });
        }
    }

    onClosing: close => {
        if (!confirmedClose && transfers.launchPending && !view.blocked && !recovery.busy && !opener.busy) {
            close.accepted = false;
            waitingForWorker = true;
            hide();
            return;
        }
        close.accepted = confirmedClose || (!view.blocked && !recovery.busy && !opener.busy && !view.editing);
        if (view.editing)
            view.cancelEdit();
    }
}
