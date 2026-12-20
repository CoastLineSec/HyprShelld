pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property var pad
    signal dismissRequested()

    enum Action { None, Clear, Reload }
    property int action: ScratchPadPanel.None
    property string expectedRevision: ""
    property bool ready: false
    property bool syncing: false
    property bool launching: false
    readonly property bool confirming: action !== ScratchPadPanel.None
    readonly property bool canLaunch: enabled && !confirming && !launching && !pad.conflict

    objectName: "scratchPadPanel"
    implicitWidth: 384
    implicitHeight: 320
    focus: true
    clip: true

    // Preserve the local selection and undo history while typing. An edit
    // arriving from another view is a new document baseline for this panel.
    function receive(initial: bool) {
        if (syncing)
            return;
        syncing = true;
        const position = editor.cursorPosition;
        editor.text = pad.text;
        editor.cursorPosition = initial ? editor.length : Math.min(position, editor.length);
        syncing = false;
    }

    function launch(saveAs: bool) {
        if (!canLaunch || (saveAs && !pad.hasText))
            return;
        launching = true;
        if (!pad.openEditor(saveAs))
            launching = false;
    }

    function confirm(reload: bool) {
        if (!reload && !pad.flush())
            return;
        expectedRevision = pad.revision;
        action = reload ? ScratchPadPanel.Reload : ScratchPadPanel.Clear;
        cancel.forceActiveFocus();
    }

    function cancelConfirmation() {
        action = ScratchPadPanel.None;
        editor.forceActiveFocus();
    }

    function applyConfirmation() {
        const pending = action;
        cancelConfirmation();
        if (pending === ScratchPadPanel.Reload)
            pad.reload();
        else if (pending === ScratchPadPanel.Clear)
            pad.clear(expectedRevision);
    }

    Component.onCompleted: {
        pad.refresh();
        receive(true);
        ready = true;
        if (enabled)
            editor.forceActiveFocus();
    }
    Component.onDestruction: if (pad?.pending) pad.flush()
    onEnabledChanged: {
        if (!ready)
            return;
        if (enabled) {
            pad.refresh();
            editor.forceActiveFocus();
        } else {
            action = ScratchPadPanel.None;
            if (pad.pending)
                pad.flush();
        }
    }
    Connections {
        target: root.pad
        function onTextChanged() {
            if (root.ready)
                root.receive(false);
        }
        function onLaunchFinished(ok: bool) {
            if (!root.launching)
                return;
            root.launching = false;
            if (ok && root.enabled)
                root.dismissRequested();
        }
    }
    Keys.onEscapePressed: {
        if (confirming)
            cancelConfirmation();
        else
            dismissRequested();
    }
    Keys.onPressed: event => {
        if (event.matches(StandardKey.Save) || event.matches(StandardKey.SaveAs)) {
            event.accepted = true;
            root.launch(true);
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            BarPanelHeading {
                text: qsTr("Scratch Pad")
                inset: 4
            }
            ShellToolButton {
                objectName: "scratchPadOpen"
                text: qsTr("Open in Notepadd")
                enabled: root.canLaunch
                font.pixelSize: 13
                onClicked: root.launch(false)
            }
        }
        ShellScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            clip: true
            focus: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ShellTextArea {
                id: editor
                objectName: "scratchPadEditor"
                focus: true
                Accessible.name: qsTr("Scratch Pad")
                placeholderText: qsTr("Jot something down…")
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                inputMethodHints: Qt.ImhSensitiveData
                readOnly: root.confirming || root.launching
                padding: 12
                font.family: ShellTheme.fontFamily
                font.pixelSize: 15
                onTextChanged: {
                    if (root.ready && !root.syncing) {
                        root.syncing = true;
                        root.pad.editDocument(textDocument);
                        root.syncing = false;
                    }
                }
            }
        }
        RowLayout {
            visible: !root.confirming && root.pad.error.length > 0
            Layout.fillWidth: true
            Text {
                objectName: "scratchPadError"
                Layout.fillWidth: true
                text: root.pad.error
                textFormat: Text.PlainText
                color: ShellTheme.error
                font.family: ShellTheme.fontFamily
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            ShellToolButton {
                objectName: "scratchPadRetry"
                text: root.pad.conflict ? qsTr("Reload") : qsTr("Retry")
                onClicked: {
                    if (root.pad.conflict)
                        root.confirm(true);
                    else if (root.pad.pending)
                        root.pad.flush();
                    else
                        root.pad.refresh();
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Text {
                objectName: "scratchPadStatus"
                Layout.fillWidth: true
                leftPadding: 4
                text: root.action === ScratchPadPanel.Reload ? qsTr("Discard your edits and reload?")
                    : root.action === ScratchPadPanel.Clear ? qsTr("Clear this note?")
                    : root.pad.error ? "" : root.pad.pending ? qsTr("Saving…")
                    : root.pad.hasText ? qsTr("Saved locally") : qsTr("Saves automatically")
                textFormat: Text.PlainText
                color: root.confirming ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                font.family: ShellTheme.fontFamily
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            ShellToolButton {
                objectName: "scratchPadClear"
                visible: !root.confirming
                enabled: root.canLaunch && root.pad.hasText
                text: qsTr("Clear")
                onClicked: root.confirm(false)
            }
            ShellButton {
                objectName: "scratchPadSave"
                visible: !root.confirming
                enabled: root.canLaunch && root.pad.hasText
                text: qsTr("Save As…")
                highlighted: true
                onClicked: root.launch(true)
            }
            ShellToolButton {
                id: cancel
                objectName: "scratchPadCancel"
                text: qsTr("Cancel")
                visible: root.confirming
                onClicked: root.cancelConfirmation()
            }
            ShellButton {
                objectName: "scratchPadConfirm"
                text: root.action === ScratchPadPanel.Reload ? qsTr("Reload") : qsTr("Clear")
                visible: root.confirming
                onClicked: root.applyConfirmation()
            }
        }
    }
}
