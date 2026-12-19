pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root
    required property var files
    required property var actions
    required property var transfers
    required property FileBrowser listing
    required property FileDialogs entryDialogs
    required property bool shortcuts
    required property bool canEdit
    readonly property bool active: editing || panel.visible || dropSheet.visible
    readonly property bool editing: batch.visible
    readonly property bool selected: listing.rows.length > 0
    readonly property bool attention: transfers.jobs.some(job =>
        ["conflict", "interrupted", "error", "retained"].includes(job.status))
    readonly property bool keys: shortcuts && canEdit && !active
    readonly property string error: actions.error || transfers.error
    property string feedback
    property var batchItems: []
    property var destination: ({})

    function report(text) {
        feedback = text;
        reset.restart();
    }
    Timer { id: reset; interval: 2400; onTriggered: root.feedback = "" }

    function clearError() {
        actions.clearError();
        transfers.clearError();
    }
    function currentSources() {
        clearError();
        return files.sources(listing.rows);
    }
    function copy(cut) {
        const items = currentSources();
        if (items.length && actions.copy(items, cut))
            report(cut ? qsTr("Cut. Paste to move.") : qsTr("Copied to clipboard"));
    }
    function copyPath() {
        const items = selected ? currentSources() : [files.destination(-1)];
        if (items[0]?.path && actions.copyPaths(items))
            report(items.length > 1 ? qsTr("Paths copied") : qsTr("Path copied"));
    }
    function terminal() {
        clearError();
        const target = files.destination(listing.selected?.isFolder ? listing.row : -1);
        if (target.path)
            actions.openTerminal(target.path);
    }
    function submit(operation, items, target, names = []) {
        if (!items.length || !target.path || !canEdit || !transfers.enqueue(operation, items, target, names))
            return false;
        report(qsTr("Added to transfers"));
        return true;
    }
    function paste(row = -1, asLink = false) {
        clearError();
        const items = actions.pasteSources();
        const move = !asLink && actions.cut;
        if (submit(asLink ? "link" : move ? "move" : "copy", items, files.destination(row)) && move)
            actions.consumeCut();
    }
    function inPlace(operation) {
        const items = currentSources();
        if (items.length)
            submit(operation, items, files.destination(-1));
    }
    function rename() {
        if (!listing.multiple) {
            if (listing.row >= 0)
                entryDialogs.edit(listing.row);
            return;
        }
        batchItems = currentSources();
        if (!batchItems.length)
            return;
        destination = files.destination(-1);
        if (!batchItems.length || !destination.path)
            return;
        nameField.text = "";
        numberFrom.value = 1;
        batch.open();
        nameField.forceActiveFocus();
    }
    function drop(items, folder, internal) {
        if (!canEdit || active || entryDialogs.active || !items.length)
            return;
        clearError();
        destination = files.destination(folder);
        if (!destination.path)
            return;
        batchItems = items;
        dropSheet.internal = internal;
        dropSheet.open();
    }
    function showTransfers() { panel.open(); }

    Shortcut { sequence: "Ctrl+A"; enabled: root.keys; onActivated: root.listing.selectAll() }
    Shortcut { sequence: "Ctrl+C"; enabled: root.keys && root.selected; onActivated: root.copy(false) }
    Shortcut { sequence: "Ctrl+X"; enabled: root.keys && root.selected; onActivated: root.copy(true) }
    Shortcut { sequence: "Ctrl+V"; enabled: root.keys && root.actions.canPaste; onActivated: root.paste() }
    Shortcut { sequence: "Ctrl+Shift+C"; enabled: root.keys; onActivated: root.copyPath() }
    Shortcut { sequence: "Ctrl+D"; enabled: root.keys && root.selected; onActivated: root.inPlace("duplicate") }
    Shortcut { sequence: "Ctrl+J"; enabled: root.shortcuts && !root.active; onActivated: root.showTransfers() }

    Connections {
        target: root.transfers
        function onJobFinished() {
            if (root.canEdit && !root.entryDialogs.active)
                root.files.refresh();
        }
        function onAttentionRequired() {
            if (!root.active && root.shortcuts && root.Window.active)
                root.showTransfers();
        }
    }
    TransfersDialog {
        id: panel
        transfers: root.transfers
        onClosed: root.listing.focusView()
    }

    ShellAppDialog {
        id: dropSheet
        objectName: "dropSheet"
        property bool internal: false
        title: qsTr("Transfer here?")
        anchors.centerIn: parent
        width: Math.min(474, root.width - 24)
        focus: true
        modal: true
        closePolicy: Popup.CloseOnEscape
        onClosed: root.listing.focusView()
        function choose(operation) {
            if (root.submit(operation, root.batchItems, root.destination))
                accept();
        }
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                color: ShellTheme.onSurface
                text: root.batchItems.length === 1 ? root.batchItems[0].path : qsTr("%1 items").arg(root.batchItems.length)
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("To %1").arg(root.destination.path || "")
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 3
                elide: Text.ElideMiddle
                color: ShellTheme.accentText
            }
            Label {
                Layout.fillWidth: true
                visible: !!root.error
                text: root.error
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.error
            }
            GridLayout {
                Layout.alignment: Qt.AlignRight
                columns: dropSheet.width < 455 ? 2 : 4
                ShellButton { text: qsTr("Cancel"); onClicked: dropSheet.reject() }
                ShellButton { text: qsTr("Link"); enabled: root.canEdit; onClicked: dropSheet.choose("link") }
                ShellButton {
                    objectName: "dropMove"
                    visible: dropSheet.internal
                    text: qsTr("Move")
                    enabled: root.canEdit
                    onClicked: dropSheet.choose("move")
                }
                ShellButton {
                    objectName: "dropCopy"
                    highlighted: true
                    text: qsTr("Copy")
                    enabled: root.canEdit
                    onClicked: dropSheet.choose("copy")
                }
            }
        }
    }

    ShellAppDialog {
        id: batch
        objectName: "batchRename"
        title: qsTr("Rename %1 items").arg(root.batchItems.length)
        anchors.centerIn: parent
        width: Math.min(620, root.width - 24)
        height: Math.min(520, root.height - 20, 238 + root.batchItems.length * 36)
        focus: true
        modal: true
        closePolicy: Popup.CloseOnEscape
        onClosed: root.listing.focusView()

        readonly property string prefix: nameField.text.trim()
        readonly property bool valid: prefix.length > 0 && !prefix.includes("/")
        function nameAt(index) {
            const source = root.batchItems[index];
            if (!source)
                return "";
            const original = source.path.slice(source.path.lastIndexOf("/") + 1);
            const dot = original.lastIndexOf(".");
            const suffix = source.folder || dot <= 0 ? "" : original.slice(dot);
            const digits = Math.max(2, String(numberFrom.value + root.batchItems.length - 1).length);
            return prefix + " " + String(numberFrom.value + index).padStart(digits, "0") + suffix;
        }
        function save() {
            if (!valid || !root.canEdit)
                return;
            const names = root.batchItems.map((source, index) => nameAt(index));
            if (root.submit("rename", root.batchItems, root.destination, names))
                accept();
        }
        contentItem: ColumnLayout {
            spacing: 9
            RowLayout {
                Layout.fillWidth: true
                Label { Layout.fillWidth: true; text: qsTr("Name"); color: ShellTheme.onSurfaceMuted }
                Label { Layout.preferredWidth: 125; text: qsTr("Start at"); color: ShellTheme.onSurfaceMuted }
            }
            RowLayout {
                Layout.fillWidth: true
                ShellTextField {
                    id: nameField
                    objectName: "batchPrefix"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 60
                    Accessible.name: qsTr("Name")
                    placeholderText: qsTr("Project")
                    onAccepted: batch.save()
                }
                ShellSpinBox {
                    id: numberFrom
                    Layout.preferredWidth: 125
                    Accessible.name: qsTr("Start at")
                    from: 1
                    to: 999999
                    editable: true
                }
            }
            ListView {
                id: preview
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: root.batchItems
                ScrollBar.vertical: ShellScrollBar {}
                delegate: RowLayout {
                    id: previewRow
                    required property int index
                    required property var modelData
                    width: preview.width - 10
                    height: 36
                    Label {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: previewRow.modelData.path.slice(previewRow.modelData.path.lastIndexOf("/") + 1)
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        color: ShellTheme.onSurfaceMuted
                    }
                    FileIcon { name: "forward"; Layout.preferredWidth: 15; Layout.preferredHeight: 15 }
                    Label {
                        objectName: "renamed-" + previewRow.index
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: batch.valid ? batch.nameAt(previewRow.index) : "—"
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        color: ShellTheme.onSurface
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: !!text
                color: ShellTheme.error
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: batch.prefix.includes("/") ? qsTr("Use a name without a slash.") : root.error
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton { text: qsTr("Cancel"); onClicked: batch.reject() }
                ShellButton {
                    objectName: "confirmBatch"
                    highlighted: true
                    text: qsTr("Rename")
                    enabled: batch.valid && root.canEdit
                    onClicked: batch.save()
                }
            }
        }
    }

    function cancelEdit() { batch.reject(); }
}
