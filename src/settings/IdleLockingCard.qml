pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root
    required property var configuration
    property var runtime: null
    property var draft: defaults()
    property var trusted: defaults()
    property string revision: ""
    property bool initialized: false
    property bool conflict: false
    property bool saving: false
    readonly property bool supported: configuration.available && configuration.idleLockSettingsSupported === true
    readonly property bool dirty: initialized && !equal(draft, trusted)
    readonly property bool editable: supported && !configuration.busy && !saving && !conflict
    readonly property string errorText: configuration.lastErrorOperation === "idle-lock"
        ? configuration.lastErrorMessage : ""
    readonly property bool runtimeFailure: runtime !== null
        && ["failed", "external-owner", "unavailable"].includes(runtime.runtimeStatus)
    objectName: "idleLockingCard"
    padding: 16
    background: Rectangle { color: ShellTheme.card; radius: 16; border.color: ShellTheme.outline }

    function defaults() { return {version: 1, enabled: false, timeoutMinutes: 5, lockBeforeSleep: true}; }
    function copy(value) { return JSON.parse(JSON.stringify(value)); }
    function equal(left, right) {
        return left.version === right.version && left.enabled === right.enabled
            && left.timeoutMinutes === right.timeoutMinutes && left.lockBeforeSleep === right.lockBeforeSleep;
    }
    function load() {
        if (!supported) return;
        trusted = copy(configuration.idleLockSettings);
        draft = copy(trusted);
        revision = configuration.revisionToken;
        initialized = true;
        conflict = false;
    }
    function observe() {
        if (!supported) return;
        const saved = configuration.idleLockSettings;
        if (!initialized || !dirty || equal(saved, draft)) load();
        else if (equal(saved, trusted)) revision = configuration.revisionToken;
        else conflict = true;
    }
    function change(key, value) {
        if (!editable) return;
        const next = copy(draft);
        next[key] = value;
        draft = next;
    }
    function save() {
        if (!editable || !dirty) return;
        saving = true;
        configuration.setIdleLockSettings(copy(draft), revision);
        if (!configuration.busy) { observe(); saving = false; }
    }
    Component.onCompleted: observe()
    onSupportedChanged: observe()
    Connections {
        target: root.configuration
        ignoreUnknownSignals: true
        function onIdleLockSettingsChanged() { root.observe(); }
        function onRevisionChanged() { root.observe(); }
        function onIdleLockMutationFinished(success, revision) {
            if (success) root.observe();
            root.saving = false;
        }
        function onBusyChanged() {
            if (!root.configuration.busy) { root.observe(); root.saving = false; }
        }
    }
    contentItem: ColumnLayout {
        spacing: 12
        Label {
            text: qsTr("Automatic locking")
            font.pixelSize: 18
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Hypridle locks this session when you are away. These settings take effect while the shell is running; manual locking remains available independently.")
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
        }
        Label {
            objectName: "idleLockError"
            Layout.fillWidth: true
            visible: !root.supported || root.conflict || root.errorText.length > 0
            text: !root.supported ? qsTr("Automatic locking preferences are unavailable.")
                : root.conflict ? qsTr("Locking preferences changed elsewhere. Your draft is preserved; load the saved settings to continue.")
                : root.errorText
            color: ShellTheme.error
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.AlertMessage
        }
        ShellSwitch {
            objectName: "idleLockEnabled"
            Layout.fillWidth: true
            Layout.minimumHeight: 44
            text: qsTr("Enable automatic locking")
            checked: root.draft.enabled
            enabled: root.editable
            onToggled: root.change("enabled", checked)
        }
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: qsTr("Lock after inactivity (minutes)")
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
            }
            ShellSpinBox {
                objectName: "idleLockTimeout"
                Layout.preferredWidth: 140
                Layout.minimumHeight: 44
                from: 1; to: 1440; editable: true
                value: root.draft.timeoutMinutes
                enabled: root.editable && root.draft.enabled
                Accessible.name: qsTr("Inactivity before locking in minutes")
                onValueModified: root.change("timeoutMinutes", value)
            }
        }
        ShellSwitch {
            objectName: "idleLockBeforeSleep"
            Layout.fillWidth: true
            Layout.minimumHeight: 44
            text: qsTr("Lock before sleep")
            checked: root.draft.lockBeforeSleep
            enabled: root.editable && root.draft.enabled
            onToggled: root.change("lockBeforeSleep", checked)
        }
        Label {
            Layout.fillWidth: true
            text: root.draft.enabled
                ? qsTr("Applications can inhibit idle locking. Sleep coordination uses a finite system delay: a failed lock or expired inhibitor cannot guarantee a locked screen before every external sleep request. These settings do not turn off displays or put the computer to sleep.")
                : qsTr("Automatic locking and lock-before-sleep coordination are off. Your timeout and sleep choice are retained. Turning this off never unlocks an existing lock screen.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            font.pixelSize: 12
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            ShellButton {
                objectName: "saveIdleLock"
                text: qsTr("Save locking")
                height: 44
                enabled: root.editable && root.dirty
                onClicked: root.save()
            }
            ShellButton {
                objectName: "discardIdleLock"
                text: root.conflict ? qsTr("Load saved") : qsTr("Discard")
                height: 44
                visible: root.dirty || root.conflict
                enabled: root.supported && !root.configuration.busy
                onClicked: root.load()
            }
            ShellButton {
                objectName: "resetIdleLock"
                text: qsTr("Use locking defaults")
                height: 44
                enabled: root.editable
                onClicked: root.draft = root.defaults()
            }
        }
        Label {
            objectName: "idleLockRuntimeStatus"
            Layout.fillWidth: true
            text: root.runtime ? root.runtime.errorText || root.runtime.statusText
                : qsTr("Automatic locking status is unavailable.")
            color: root.runtime && (root.runtime.errorText || root.runtimeFailure) ? ShellTheme.error : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
        ShellButton {
            objectName: "retryIdleLock"
            text: qsTr("Retry automatic locking")
            Layout.minimumHeight: 44
            visible: root.runtime && (root.runtime.errorText.length > 0 || root.runtimeFailure)
            enabled: root.runtime && root.runtime.available && !root.runtime.requestPending
                && root.supported && root.trusted.enabled && !root.dirty && !root.conflict
            onClicked: root.runtime.retry()
        }
    }
}
