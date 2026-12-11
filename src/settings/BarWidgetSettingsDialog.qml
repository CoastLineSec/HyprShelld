pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

ShellDialog {
    id: root

    required property var definitions
    required property var savedSettings
    required property var current
    required property bool writable
    required property bool busy
    required property string errorText
    required property string saveButtonName
    property bool validDraft: true

    property string instanceId: ""
    property var initial: ({})
    property var draft: ({})
    property bool saveAttempted: false
    readonly property bool stale: !same(current, initial)
    readonly property bool editable: writable && !busy && !stale
    readonly property string feedback: !writable ? qsTr("This widget is unavailable for editing.")
        : stale ? qsTr("This widget changed. Reopen its settings to use the latest values.")
        : saveAttempted ? errorText : ""
    signal settingsRequested(var settings)

    function same(a, b) {
        if (!a || !b || Object.keys(a).length !== Object.keys(b).length)
            return false;
        return Object.keys(a).every(key => {
            const left = a[key];
            const right = b[key];
            if (left === right)
                return true;
            // UUID-list settings are unordered. Qt may expose a QVariantList as a sequence.
            if (!left || !right || typeof left !== "object" || typeof right !== "object"
                    || typeof left.length !== "number" || typeof right.length !== "number")
                return false;
            const ids = new Set(Array.from(right));
            return left.length === ids.size && Array.from(left).every(id => ids.has(id));
        });
    }

    function edit(id) {
        instanceId = id;
        if (!current || !writable || busy || definitions.length === 0)
            return;
        initial = current;
        draft = Object.assign({}, current);
        saveAttempted = false;
        open();
    }

    function finishSave() {
        if (opened && saveAttempted && same(current, draft))
            close();
    }
    onCurrentChanged: { if (saveAttempted) Qt.callLater(finishSave); }
    onClosed: instanceId = ""

    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(540, parent ? parent.width - 16 : 540)
    height: Math.min(implicitHeight, parent ? parent.height - 16 : implicitHeight)
    closePolicy: Popup.CloseOnEscape

    footer: DialogButtonBox {
        ShellButton {
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            onClicked: root.close()
        }
        ShellButton {
            objectName: root.saveButtonName
            text: root.busy && root.saveAttempted ? qsTr("Saving…") : qsTr("Save")
            DialogButtonBox.buttonRole: DialogButtonBox.ApplyRole
            highlighted: true
            enabled: root.editable && root.validDraft && !root.same(root.current, root.draft)
            onClicked: {
                root.saveAttempted = true;
                root.settingsRequested(root.draft);
            }
        }
    }
}
