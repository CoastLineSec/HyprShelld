pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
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
    property var preferences: null
    property var secretFolder: null
    property bool closeAfterLock: false
    function showSecretFolder() {
        if (secretFolder && (preferences?.values.secretEnabled || secretFolder.active))
            secretDialog.open();
    }
    Component.onCompleted: secretFolder?.setDesktopVisible(SessionLockState.desktopVisible)
    Connections {
        target: window.secretFolder ? SessionLockState : null
        function onDesktopVisibleChanged() {
            window.secretFolder.setDesktopVisible(SessionLockState.desktopVisible);
        }
    }
    Connections {
        target: window.secretFolder
        function onChanged() {
            if (!window.secretFolder.active && !window.preferences?.values.secretEnabled)
                secretDialog.close();
            if (window.closeAfterLock && !window.secretFolder.busy && !window.secretFolder.active) {
                window.closeAfterLock = false;
                Qt.callLater(() => window.close());
            }
        }
    }
    Connections {
        target: window.secretFolder ? window.preferences : null
        function onChanged() {
            if (!window.preferences.values.secretEnabled && !window.secretFolder.active)
                secretDialog.close();
        }
    }
    SecretFolderDialog {
        id: secretDialog
        vault: window.secretFolder
        accessibleSession: SessionLockState.desktopVisible
    }
    property var pins: null
    property var session: null
    property string initialFolder: ""
    property bool lastWindow: true
    property bool skipSessionSave: false
    property bool lifecycleBlocked: false
    property bool confirmedClose: false
    readonly property bool unsavedChanges: view.editing

    title: qsTr("Files")
    flags: Qt.Window | Qt.FramelessWindowHint
    header: ShellAppHeader {
        appId: "Files"
        ShellAction {
            objectName: "action-new"
            glyph: "folder-plus"
            hint: qsTr("New folder")
            enabled: !!view.pane?.canEdit
            onClicked: view.pane.newFolder()
        }
        ShellAction {
            glyph: "search"
            hint: qsTr("Find files")
            enabled: !!view.pane?.ready
            onClicked: view.pane.search()
        }
        ShellAction {
            objectName: "action-more"
            glyph: "ellipsis"
            hint: qsTr("More actions")
            enabled: !!view.pane?.ready
            onClicked: view.pane.more(this)
        }
    }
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
        preferences: window.preferences
        secretFolder: window.secretFolder
        onShowSecretFolder: window.showSecretFolder()
        pins: window.pins
        session: window.session
        initialFolder: window.initialFolder
        opener: window.opener
        recovery: window.recovery
        library: window.library
        details: window.details
        actions: window.actions
        transfers: window.transfers
        enabled: !window.lifecycleBlocked && !saveFailed.visible && !secretDialog.visible
        onNewWindow: path => window.newWindow(path)
        onCloseWindow: window.close()
    }

    ShellAppDialog {
        id: saveFailed
        objectName: "sessionSaveFailed"
        title: qsTr("Couldn’t save open tabs")
        anchors.centerIn: parent
        width: Math.min(440, window.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        onOpened: cancel.forceActiveFocus()
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
                text: qsTr("Check permissions and free space, then try again. Closing now may restore an older session next time.")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton {
                    id: cancel
                    text: qsTr("Cancel")
                    onClicked: saveFailed.reject()
                }
                ShellButton {
                    text: qsTr("Close anyway")
                    onClicked: {
                        saveFailed.accept();
                        window.skipSessionSave = true;
                        window.close();
                        window.skipSessionSave = false;
                    }
                }
            }
        }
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
        if (lastWindow && secretFolder && (secretFolder.busy || secretFolder.active)) {
            close.accepted = false;
            closeAfterLock = true;
            secretFolder.lock();
            showSecretFolder();
            return;
        }
        if (!confirmedClose && transfers.launchPending && !view.blocked && !recovery.busy && !opener.busy) {
            close.accepted = false;
            waitingForWorker = true;
            hide();
            return;
        }
        close.accepted = confirmedClose || (!view.blocked && !recovery.busy && !opener.busy && !view.editing);
        if (view.editing)
            view.cancelEdit();
        if (close.accepted && lastWindow && !confirmedClose && !skipSessionSave && !view.saveSession()) {
            close.accepted = false;
            show();
            saveFailed.open();
        }
    }
}
