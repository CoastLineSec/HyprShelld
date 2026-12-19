pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import HyprShelld.UI
import "EmailRecipients.js" as Recipients

EmailButton {
    id: root

    required property var store
    required property string scope
    required property string draftId
    required property string subject
    required property string to
    required property string cc
    required property string plainBody
    property string formatting: ""
    required property bool compact
    readonly property bool busy: actions.visible || review.visible || picker.visible
    readonly property var inputMethod: Qt.inputMethod
    property var snapshot: null
    signal duplicate()
    signal saveTemplate()
    signal reviewing()
    signal checkAddress(bool carbonCopy, int index)

    objectName: "emailDraftActions"
    text: qsTr("More")
    Accessible.name: qsTr("More draft actions")
    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 4
    implicitHeight: compact ? 36 : 42
    onClicked: actions.open()

    function cancel() {
        actions.close();
        review.close();
        picker.close();
        snapshot = null;
    }

    function reviewExport() {
        if (!enabled || !store)
            return;
        inputMethod.commit();
        // Parse the complete text, including the entry currently being edited.
        // Bcc is deliberately absent from this component and the file writer.
        const fields = {subject, plainBody, to: "", cc: ""};
        if (formatting)
            fields.formatting = formatting;
        for (const key of ["to", "cc"]) {
            const tokens = Recipients.split(key === "to" ? to : cc);
            const invalid = tokens.findIndex(token => !Recipients.parse(token).valid);
            if (invalid >= 0) {
                checkAddress(key === "cc", invalid);
                return;
            }
            fields[key] = tokens.join(",");
        }
        store.cancelExport();
        reviewing();
        snapshot = fields;
        review.open();
    }

    Shortcut {
        sequence: "Ctrl+D"
        enabled: root.visible && root.enabled && !root.busy
        onActivated: root.duplicate()
    }
    Shortcut {
        sequence: "Ctrl+Shift+E"
        enabled: root.visible && root.enabled && !root.busy
        onActivated: root.reviewExport()
    }

    component ActionItem: MenuItem {
        id: action
        required property string keys
        implicitHeight: 44
        horizontalPadding: 12
        Accessible.name: text
        Accessible.description: keys
        contentItem: RowLayout {
            spacing: 16
            Label {
                Layout.fillWidth: true
                text: action.text
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.weight: Font.Medium
            }
            Label {
                text: action.keys
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
        }
        background: EmailHighlight {
            selected: action.highlighted
            hovered: action.hovered
            pressed: action.down
            focused: action.visualFocus
        }
    }

    Menu {
        id: actions
        objectName: "emailDraftMenu"
        popupType: Popup.Item
        y: root.height + 4
        x: root.width - width
        width: 282
        padding: 6
        modal: true
        background: ShellSectionBackground {}
        ActionItem {
            objectName: "emailDraftDuplicate"
            text: qsTr("Duplicate draft")
            keys: "Ctrl+D"
            onTriggered: root.duplicate()
        }
        ActionItem {
            objectName: "emailDraftSaveTemplate"
            text: qsTr("Save as template…")
            keys: ""
            onTriggered: root.saveTemplate()
        }
        ActionItem {
            objectName: "emailDraftExport"
            text: qsTr("Export .eml…")
            keys: "Ctrl+Shift+E"
            onTriggered: root.reviewExport()
        }
    }

    ShellAppDialog {
        id: review
        objectName: "emailDraftExportReview"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(510, parent ? parent.width - 32 : 510)
        modal: true
        focus: true
        title: qsTr("Export email draft")
        closePolicy: Popup.CloseOnEscape
        onOpened: choose.forceActiveFocus(Qt.TabFocusReason)
        onRejected: root.snapshot = null
        contentItem: ColumnLayout {
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: root.snapshot?.subject || qsTr("No subject")
                textFormat: Text.PlainText
                font.pixelSize: 16
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                color: ShellTheme.onSurface
            }
            ShellScrollView {
                id: addressScroll
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(104, addresses.implicitHeight)
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                Label {
                    id: addresses
                    width: Math.max(0, addressScroll.availableWidth - 14)
                    text: [root.snapshot?.to ? qsTr("To  %1").arg(Recipients.split(root.snapshot.to).join(", ")) : "",
                           root.snapshot?.cc ? qsTr("Cc  %1").arg(Recipients.split(root.snapshot.cc).join(", ")) : ""]
                        .filter(Boolean).join("\n") || qsTr("No visible recipients")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
            }
            RowLayout {
                spacing: 8
                EmailIcon { name: "attachment" }
                Label {
                    readonly property int count: root.store?.items.length || 0
                    Layout.fillWidth: true
                    text: !count ? qsTr("No attachments")
                        : (count === 1 ? qsTr("1 attachment") : qsTr("%1 attachments").arg(count))
                            + " · " + Qt.locale().formattedDataSize(root.store.totalBytes, 1)
                    color: ShellTheme.onSurfaceMuted
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
            Label {
                Layout.fillWidth: true
                text: qsTr("The .eml file includes the message and attached files. Bcc addresses stay in the local draft.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                EmailButton {
                    objectName: "emailDraftExportCancel"
                    text: qsTr("Cancel")
                    onClicked: review.reject()
                }
                EmailButton {
                    id: choose
                    objectName: "emailDraftExportChoose"
                    text: qsTr("Choose location…")
                    highlighted: true
                    onClicked: {
                        if (!root.enabled || !root.snapshot)
                            return;
                        review.close();
                        picker.selectedFile = root.store.suggestedMessage(root.snapshot.subject);
                        picker.open();
                    }
                }
            }
        }
    }

    Dialogs.FileDialog {
        id: picker
        objectName: "emailDraftExportFile"
        title: qsTr("Export email draft")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: [qsTr("Email message (*.eml)")]
        defaultSuffix: "eml"
        options: Dialogs.FileDialog.DontConfirmOverwrite | Dialogs.FileDialog.DontResolveSymlinks
        onAccepted: {
            if (root.enabled && root.snapshot)
                root.store.saveMessage(root.scope, root.draftId, root.snapshot, selectedFile);
            root.snapshot = null;
        }
        onRejected: root.snapshot = null
    }
}
