pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root

    required property var mail
    readonly property var inputMethod: Qt.inputMethod
    required property string scope
    required property string account
    required property bool available
    property string owner: ""
    property string pending: ""
    property string error: ""
    property bool conflict: false
    property bool fromDraft: false
    property var entries: []
    property var original: null
    readonly property bool editing: !!original
    readonly property var current: entries[chooser.currentIndex]
    readonly property bool ready: visible && available && !!owner && owner === scope && !pending && !confirm.visible
    readonly property bool dirty: editing && (nameField.text !== original.name || subject.text !== original.subject
        || body.text !== original.plainBody || nameField.inputMethodComposing || subject.inputMethodComposing
        || body.inputMethodComposing)
    readonly property string problem: !editing ? ""
        : nameField.length > 80 ? qsTr("Shorten the name to 80 characters or fewer.")
        : subject.length > 998 ? qsTr("Shorten the subject to 998 characters or fewer.")
        : body.length > 32768 ? qsTr("Shorten the message to 32,768 characters or fewer.")
        : !nameField.text.trim() ? qsTr("Give this template a name.")
        : !subject.text.trim() && !body.text.trim() ? qsTr("Add a subject or message.")
        : ""
    signal chosen(string subject, string plainBody)

    objectName: "emailTemplates"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(588, parent ? parent.width - 28 : 588)
    height: Math.min(510, parent ? parent.height - 28 : 510)
    modal: true
    focus: true
    closePolicy: Popup.NoAutoClose
    title: !editing ? qsTr("Email templates") : original.templateId ? qsTr("Edit template") : qsTr("New template")

    function browse() {
        if (!available || !scope || visible)
            return;
        owner = scope;
        open();
        request("templates", {});
    }

    function copyText(titleText, message) {
        if (!available || !scope || visible)
            return;
        owner = scope;
        fromDraft = true;
        open();
        edit({templateId: "", revision: "0", name: "", subject: titleText, plainBody: message});
    }

    function createTemplate() {
        edit({templateId: "", revision: "0", name: "", subject: "", plainBody: ""});
    }

    function edit(entry) {
        original = entry;
        error = "";
        nameField.text = entry.name;
        subject.text = entry.subject;
        body.text = entry.plainBody;
        body.cursorPosition = 0;
        nameField.forceActiveFocus(Qt.TabFocusReason);
        nameField.selectAll();
    }

    function preview() {
        original = null;
        nameField.clear();
        subject.text = current?.subject || "";
        body.text = current?.plainBody || "";
        subject.cursorPosition = 0;
        body.cursorPosition = 0;
        (current ? chooser : first).forceActiveFocus(Qt.TabFocusReason);
    }

    function back() {
        if (!editing || fromDraft) {
            close();
            return;
        }
        error = "";
        preview();
        if (conflict)
            request("templates", {});
    }

    function request(operation, values) {
        if (!ready)
            return;
        pending = operation;
        error = "";
        mail.requestDraft(operation, owner, values);
    }

    function save() {
        inputMethod.commit();
        if (!ready || !editing || problem)
            return;
        // Never include the originating message, addresses, files or sender.
        request("saveTemplate", {templateId: conflict ? "" : original.templateId,
            revision: conflict ? "0" : original.revision, name: nameField.text.trim(),
            subject: subject.text, plainBody: body.text});
    }

    onAvailableChanged: if (!available) close()
    onScopeChanged: if (owner && owner !== scope) close()
    onClosed: {
        confirm.close();
        chooser.popup.close();
        owner = "";
        original = null;
        entries = [];
        fromDraft = false;
        conflict = false;
        error = "";
        pending = "";
        nameField.clear();
        subject.clear();
        body.clear();
    }

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onDraftFinished(operation, scope, result, error) {
            if (!root.visible || !root.available || scope !== root.owner || scope !== root.scope
                    || !root.pending || operation !== root.pending)
                return;
            root.pending = "";
            if (error) {
                root.error = error;
                if (result.conflict)
                    root.conflict = true;
                return;
            }
            if (root.fromDraft) {
                root.close();
                return;
            }
            root.conflict = false;
            root.entries = Array.from(result.templates);
            const index = root.entries.findIndex(item => item.templateId === result.savedId);
            chooser.currentIndex = root.entries.length ? Math.max(0, index) : -1;
            root.preview();
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.ready && !chooser.popup.visible && !body.inputMethodComposing
            && !nameField.inputMethodComposing && !subject.inputMethodComposing
        onActivated: cancel.click()
    }
    Shortcut {
        sequences: [StandardKey.Save]
        enabled: saveButton.visible && saveButton.enabled
        onActivated: root.save()
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        wrapMode: Text.Wrap
    }
    component Action: EmailButton {
        implicitHeight: 40
        implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 4
        horizontalPadding: root.width < 500 ? 10 : 14
        enabled: root.ready
    }

    contentItem: ColumnLayout {
        spacing: 10
        Caption {
            text: qsTr("Local to %1").arg(root.account)
            elide: Text.ElideRight
            maximumLineCount: 1
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !root.editing && !!root.current
            ShellComboBox {
                id: chooser
                objectName: "emailTemplatePicker"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: 40
                model: root.entries
                textRole: "name"
                Accessible.name: qsTr("Choose a template")
                enabled: root.ready && !root.conflict
                onActivated: root.preview()
            }
            Action {
                id: create
                objectName: "emailTemplateNew"
                text: qsTr("New template")
                enabled: root.ready && !root.conflict && root.entries.length < 64
                onClicked: root.createTemplate()
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !root.editing && !root.current
            Item { Layout.fillHeight: true }
            Caption {
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurface
                font.pixelSize: 18
                font.weight: Font.DemiBold
                text: root.pending ? qsTr("Loading templates…") : root.error ? qsTr("Templates unavailable") : qsTr("No templates yet")
            }
            Caption {
                horizontalAlignment: Text.AlignHCenter
                visible: !root.pending && !root.error
                text: qsTr("Save a subject and message you send often.")
            }
            Action {
                id: first
                objectName: "emailTemplateFirst"
                Layout.alignment: Qt.AlignHCenter
                visible: !root.pending && !root.error
                text: qsTr("New template")
                highlighted: true
                onClicked: root.createTemplate()
            }
            Item { Layout.fillHeight: true }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 8
            visible: root.editing || !!root.current
            Caption {
                visible: root.editing
                Layout.fillWidth: false
                text: qsTr("Name")
            }
            ShellTextField {
                id: nameField
                objectName: "emailTemplateName"
                visible: root.editing
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: 38
                placeholderText: qsTr("Template name")
                Accessible.name: qsTr("Template name")
                selectByMouse: true
                readOnly: !root.ready
                onAccepted: subject.forceActiveFocus(Qt.TabFocusReason)
            }
            Caption {
                Layout.fillWidth: false
                text: qsTr("Subject")
            }
            ShellTextField {
                id: subject
                objectName: "emailTemplateSubject"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: 38
                Accessible.name: qsTr("Subject")
                placeholderText: root.editing ? qsTr("Optional subject") : qsTr("No subject")
                font.weight: Font.DemiBold
                readOnly: !root.editing || !root.ready
                selectByMouse: true
                onAccepted: body.forceActiveFocus(Qt.TabFocusReason)
            }
        }
        ShellScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 40
            Layout.minimumWidth: 0
            visible: root.editing || !!root.current
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ShellTextArea {
                id: body
                objectName: "emailTemplateBody"
                implicitWidth: 160
                Accessible.name: qsTr("Template message")
                placeholderText: root.editing ? qsTr("Write your message…") : qsTr("No message")
                readOnly: !root.editing || !root.ready
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                padding: 12
                font.pixelSize: 15
                selectByMouse: true
                Keys.onTabPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
                Keys.onBacktabPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
            }
        }
        Caption {
            objectName: "emailTemplateHint"
            visible: !!text
            text: root.error || (root.editing ? root.problem || qsTr("Only the subject and message are saved. Check the text for personal details.")
                : root.entries.length >= 64 ? qsTr("This account has 64 templates. Delete one to create another.")
                : root.current ? qsTr("Starts a new draft with no recipients or files. The sender’s signature follows your preferences.") : "")
            color: root.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Action {
                id: cancel
                objectName: "emailTemplateCancel"
                text: root.editing ? qsTr("Cancel") : qsTr("Close")
                onClicked: root.dirty ? confirm.open() : root.back()
            }
            Item { Layout.fillWidth: true }
            Action {
                objectName: "emailTemplateReload"
                visible: !!root.error && !root.editing
                text: qsTr("Reload")
                onClicked: root.request("templates", {})
            }
            Action {
                objectName: "emailTemplateDelete"
                visible: !root.editing && !!root.current && !root.error
                text: qsTr("Delete…")
                onClicked: confirm.open()
            }
            Action {
                objectName: "emailTemplateEdit"
                visible: !root.editing && !!root.current && !root.error
                text: qsTr("Edit")
                onClicked: root.edit(root.current)
            }
            Action {
                id: use
                objectName: "emailTemplateUse"
                visible: !root.editing && !!root.current && !root.error
                highlighted: true
                text: qsTr("Use template")
                onClicked: {
                    const titleText = root.current.subject;
                    const message = root.current.plainBody;
                    root.close();
                    root.chosen(titleText, message);
                }
            }
            Action {
                id: saveButton
                objectName: "emailTemplateSave"
                visible: root.editing
                highlighted: true
                enabled: root.ready && !root.problem && (root.dirty || root.conflict)
                text: root.pending ? qsTr("Saving…") : root.conflict ? qsTr("Save as new") : qsTr("Save template")
                onClicked: root.save()
            }
        }
    }

    ShellAppDialog {
        id: confirm
        objectName: "emailTemplateConfirm"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(408, root.width - 12)
        modal: true
        focus: true
        title: root.editing ? qsTr("Discard template changes?") : qsTr("Delete template?")
        closePolicy: Popup.CloseOnEscape
        onOpened: keep.forceActiveFocus(Qt.TabFocusReason)
        contentItem: ColumnLayout {
            spacing: 16
            Caption {
                color: ShellTheme.onSurface
                text: root.editing ? qsTr("Your unsaved changes will be lost.")
                    : qsTr("Delete “%1” from this account? Drafts you created from it will stay.").arg(root.current?.name || "")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Action {
                    id: keep
                    objectName: "emailTemplateKeep"
                    text: qsTr("Cancel")
                    enabled: true
                    onClicked: confirm.reject()
                }
                Action {
                    objectName: "emailTemplateConfirmAction"
                    text: root.editing ? qsTr("Discard") : qsTr("Delete")
                    enabled: true
                    onClicked: {
                        confirm.close();
                        if (root.editing)
                            root.back();
                        else if (root.current)
                            root.request("deleteTemplate", {templateId: root.current.templateId, revision: root.current.revision});
                    }
                }
            }
        }
    }
}
