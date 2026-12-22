pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Popup {
    id: menu
    required property var spelling
    required property var editor
    property bool confirming: false
    property point anchor
    signal optionsRequested()
    objectName: "spellingMenu"
    parent: Overlay.overlay
    x: Math.max(6, Math.min(anchor.x, parent.width - width - 6))
    y: Math.max(6, Math.min(anchor.y, parent.height - height - 6))
    width: Math.min(256, parent.width - 12)
    padding: 6
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: ShellSectionBackground { emphasis: ShellTheme.outline }

    function present(position: point) {
        confirming = false;
        anchor = editor.mapToItem(parent, position);
        open();
    }

    onAboutToHide: spelling.dismiss()
    Connections {
        target: menu.spelling
        function onChanged() {
            if (menu.visible && !menu.spelling.word)
                menu.close();
        }
    }

    component Entry: ShellToolButton {
        Layout.fillWidth: true
        Layout.preferredHeight: 30
        horizontalPadding: 10
        contentItem: Label {
            text: parent.text
            textFormat: Text.PlainText
            color: parent.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
    }

    contentItem: ColumnLayout {
        spacing: 1
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            padding: 8
            text: menu.confirming
                ? qsTr("Add “%1” to your %2 personal dictionary? Other apps using it may also recognize this word.")
                    .arg(menu.spelling.word).arg(menu.spelling.dictionary)
                : menu.spelling.word
            textFormat: Text.PlainText
            wrapMode: menu.confirming ? Text.Wrap : Text.NoWrap
            elide: menu.confirming ? Text.ElideNone : Text.ElideRight
            color: menu.confirming ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
        }
        Label {
            visible: !menu.confirming && !menu.spelling.suggestions.length
            color: ShellTheme.onSurfaceMuted
            text: menu.spelling.suggesting ? qsTr("Checking…") : qsTr("No suggestions")
            leftPadding: 10
            padding: 4
        }
        Repeater {
            model: menu.spelling.suggestions
            Entry {
                required property string modelData
                required property int index
                visible: !menu.confirming
                enabled: !!menu.editor && !menu.editor.readOnly
                objectName: "spellingSuggestion" + index
                text: modelData
                onClicked: menu.spelling.correct(modelData)
            }
        }
        Rectangle {
            visible: !menu.confirming
            Layout.fillWidth: true
            implicitHeight: 1
            color: ShellTheme.outline
        }
        Entry {
            visible: !menu.confirming
            objectName: "ignoreSpelling"
            text: qsTr("Ignore in This Tab")
            onClicked: menu.spelling.ignore()
        }
        Entry {
            visible: !menu.confirming
            objectName: "addSpelling"
            text: qsTr("Add to Dictionary…")
            onClicked: menu.confirming = true
        }
        Entry {
            visible: !menu.confirming
            objectName: "spellingSettings"
            text: qsTr("Spelling Settings…")
            onClicked: {
                menu.close();
                menu.optionsRequested();
            }
        }
        RowLayout {
            visible: menu.confirming
            Item { Layout.fillWidth: true }
            ShellButton { text: qsTr("Cancel"); onClicked: menu.close() }
            ShellButton {
                text: qsTr("Add")
                highlighted: true
                objectName: "confirmSpellingAdd"
                onClicked: menu.spelling.add()
            }
        }
    }
}
