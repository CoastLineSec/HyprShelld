pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: dialogs
    required property var files
    required property var opener
    readonly property bool editing: editor.visible
    readonly property bool active: editing || chooser.visible
    signal finished()

    function edit(row) {
        if (active || !files.beginEdit(row))
            return;
        editor.previous = row < 0 ? "" : files.entry(row).fileName;
        editor.problem = "";
        input.text = editor.previous || qsTr("New Folder");
        editor.open();
        input.forceActiveFocus();
        const dot = input.text.lastIndexOf(".");
        input.select(0, row >= 0 && !files.entry(row).isFolder && dot > 0 ? dot : input.text.length);
    }

    function cancelEdit() {
        if (!files.mutating)
            editor.reject();
    }

    Connections {
        target: dialogs.files
        function onMutationFinished(error) {
            if (!editor.visible)
                return;
            if (!error) {
                editor.accept();
                return;
            }
            editor.problem = error;
            input.forceActiveFocus();
        }
        function onDocumentRequested(path) { dialogs.opener.open(path); }
        function onChooseApplication(path) { dialogs.opener.choose(path); }
    }

    Connections {
        target: dialogs.opener
        function onChoicesReady() {
            if (dialogs.enabled)
                chooser.open();
            else
                dialogs.opener.cancel();
        }
    }

    ShellAppDialog {
        id: editor
        objectName: "nameDialog"
        property string previous
        property string problem
        title: previous ? qsTr("Rename") : qsTr("New folder")
        anchors.centerIn: parent
        width: Math.min(420, dialogs.width - 32)
        modal: true
        focus: true
        closePolicy: dialogs.files.mutating ? Popup.NoAutoClose : Popup.CloseOnEscape
        onRejected: dialogs.files.cancelEdit()
        onClosed: dialogs.finished()

        function apply() {
            if (!commit.enabled)
                return;
            problem = "";
            if (previous)
                dialogs.files.renameItem(previous, input.text);
            else
                dialogs.files.createFolder(input.text);
        }

        contentItem: ColumnLayout {
            spacing: 12
            ShellTextField {
                id: input
                objectName: "entryName"
                Layout.fillWidth: true
                Accessible.name: editor.previous ? qsTr("New name") : qsTr("Folder name")
                selectByMouse: true
                enabled: !dialogs.files.mutating
                onTextEdited: editor.problem = ""
                onAccepted: editor.apply()
            }
            Label {
                objectName: "nameError"
                Layout.fillWidth: true
                visible: text.length > 0
                text: editor.problem
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.error
                Accessible.role: Accessible.AlertMessage
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton {
                    text: qsTr("Cancel")
                    enabled: !dialogs.files.mutating
                    onClicked: editor.reject()
                }
                ShellButton {
                    id: commit
                    objectName: "confirmName"
                    text: editor.previous ? qsTr("Rename") : qsTr("Create")
                    enabled: input.text.length > 0 && input.text !== editor.previous && !dialogs.files.mutating
                    highlighted: true
                    onClicked: editor.apply()
                }
            }
        }
    }

    ShellAppDialog {
        id: chooser
        objectName: "appChooser"
        anchors.centerIn: parent
        title: qsTr("Open with")
        width: Math.min(450, dialogs.width - 32)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onRejected: dialogs.opener.cancel()
        onClosed: dialogs.finished()
        onOpened: choices.forceActiveFocus()
        function launch(id) {
            accept();
            dialogs.opener.launch(id);
        }
        contentItem: ColumnLayout {
            spacing: 10
            ListView {
                id: choices
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(45 * count, Math.max(80, dialogs.height - 200))
                clip: true
                model: dialogs.opener.applications
                Accessible.name: qsTr("Applications")
                Keys.onReturnPressed: if (currentIndex >= 0) chooser.launch(dialogs.opener.applications[currentIndex].id)
                Keys.onEnterPressed: if (currentIndex >= 0) chooser.launch(dialogs.opener.applications[currentIndex].id)
                ScrollBar.vertical: ShellScrollBar {}
                delegate: ShellItemDelegate {
                    id: handler
                    required property var modelData
                    required property int index
                    width: choices.width
                    height: 44
                    objectName: "handler-" + index
                    selectedOption: ListView.isCurrentItem
                    Accessible.name: modelData.name
                    contentItem: Label {
                        text: handler.modelData.isDefault ? qsTr("%1 (default)").arg(handler.modelData.name) : handler.modelData.name
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                        color: ShellTheme.onSurface
                    }
                    onClicked: chooser.launch(modelData.id)
                }
            }
            ShellButton {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Cancel")
                onClicked: chooser.reject()
            }
        }
    }
}
