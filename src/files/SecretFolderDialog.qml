pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: panel
    required property var vault
    required property bool accessibleSession
    property string page: ""
    property string note: ""
    property string selected: ""
    property string selectedVersion: ""
    property url backupSource
    readonly property string phase: vault?.state ?? "absent"
    readonly property bool busy: !!vault?.busy
    readonly property bool documents: phase === "open"
    readonly property bool setup: phase === "absent"
    readonly property bool locked: phase === "locked"
    readonly property bool changing: page === "change"
    readonly property bool confirming: page === "verify"
    readonly property bool credentials: !documents && (locked || confirming || page === "restore")
    readonly property bool usingKey: page === "restore" || useRecovery.checked
    readonly property bool passwordReady: newPassword.text.length >= 12 && newPassword.text === repeatPassword.text
    readonly property var chosen: vault?.items?.[list.currentIndex] ?? null

    objectName: "secretFolderDialog"
    title: qsTr("Secret Folder")
    anchors.centerIn: parent
    width: Math.min(554, parent.width - 24)
    height: Math.min(530, parent.height - 24)
    modal: true
    focus: true
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    onOpened: {
        clearForm();
        if (!busy && phase !== "pending")
            vault.refresh();
    }
    onClosed: clearForm()
    onAccessibleSessionChanged: if (!accessibleSession && visible) close()

    function clearPasswords() {
        password.clear();
        newPassword.clear();
        repeatPassword.clear();
        confirmation.clear();
    }
    function clearForm() {
        clearPasswords();
        panel.page = "";
        panel.selected = "";
        panel.selectedVersion = "";
        panel.note = "";
        recoveryText.text = "";
        backupSource = "";
        useRecovery.checked = false;
        hardware.checked = false;
        vault?.forgetRecovery();
    }
    function stepTo(action) {
        note = "";
        page = action;
        if (scroll.contentItem instanceof Flickable)
            (scroll.contentItem as Flickable).contentY = 0;
        if (credentials)
            password.forceActiveFocus();
    }
    function decide(action) {
        selected = chosen?.name ?? "";
        selectedVersion = chosen?.version ?? "";
        if (selected)
            stepTo(action);
    }
    function submit() {
        if (!submitButton.enabled || !submitButton.visible)
            return;
        if (confirming)
            vault.create(capacity.value, newPassword.text, password.text, hardware.checked);
        else if (changing)
            vault.changePassword(password.text, newPassword.text, usingKey);
        else if (page === "restore")
            vault.restoreBackup(backupSource, password.text);
        else if (page === "remove")
            vault.removeVault(password.text, usingKey, confirmation.text);
        else
            vault.unlock(password.text, usingKey);
        clearPasswords();
    }
    Connections {
        target: panel.vault
        function onClearSensitiveFields() {
            panel.clearForm();
            input.close();
            output.close();
            if (!panel.accessibleSession)
                panel.close();
        }
        function onChanged() {
            if (!panel.visible || panel.busy)
                return;
            if (panel.vault.error && (panel.confirming || panel.page === "delete")) {
                panel.clearForm();
            } else if (panel.phase === "pending") {
                panel.clearForm();
            }
        }
        function onCompleted(operation) {
            if (!panel.visible)
                return;
            if (operation !== "refresh") {
                panel.clearForm();
                if (operation === "create")
                    panel.note = qsTr("Folder created. Unlock it to add documents.");
                if (operation === "change")
                    panel.note = qsTr("Password changed. Your recovery key still works.");
                if (operation === "backup")
                    panel.note = qsTr("Encrypted backup saved. Keep its recovery key separately.");
                if (operation === "restore")
                    panel.note = qsTr("Backup restored. Unlock with the original password or recovery key.");
                if (operation === "export")
                    panel.note = qsTr("An unencrypted copy was saved outside Secret Folder.");
            }
            if (panel.locked)
                password.forceActiveFocus();
        }
    }
    Dialogs.FileDialog {
        id: input
        property bool restoring: false
        title: restoring ? qsTr("Choose an encrypted backup") : qsTr("Copy a document into Secret Folder")
        fileMode: Dialogs.FileDialog.OpenFile
        onAccepted: {
            if (restoring) {
                panel.backupSource = selectedFile;
                panel.stepTo("restore");
            } else {
                panel.vault.importFile(selectedFile);
            }
        }
    }
    Dialogs.FileDialog {
        id: output
        property bool backup: false
        title: backup ? qsTr("Save encrypted backup under a new name") : qsTr("Save an unencrypted copy under a new name")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: backup ? "luks" : ""
        onAccepted: {
            if (backup)
                panel.vault.backup(selectedFile);
            else if (panel.page === "export")
                panel.vault.exportFile(panel.selected, selectedFile);
        }
    }
    component Line: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
    }
    component PrivateField: ShellTextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Accessible.name: placeholderText
        echoMode: TextInput.Password
        passwordMaskDelay: 0
        maximumLength: 1024
        inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
        onAccepted: panel.submit()
    }

    contentItem: ColumnLayout {
        spacing: 10
        Line {
            objectName: "secretStatus"
            font.pixelSize: 17
            font.weight: Font.DemiBold
            color: panel.phase === "pending" ? ShellTheme.warning : ShellTheme.accentText
            text: panel.phase === "pending" ? qsTr("Lock pending")
                : panel.phase === "unavailable" ? qsTr("Storage unavailable")
                : panel.documents ? qsTr("Unlocked")
                : panel.locked ? (panel.vault?.hardware ? qsTr("Locked · Password + TPM 2.0") : qsTr("Locked · Password"))
                : panel.page === "key" ? qsTr("Save your recovery key")
                : panel.confirming ? qsTr("Verify your key and set a password")
                : panel.page === "restore" ? qsTr("Restore a backup")
                : qsTr("Set up an encrypted folder")
        }
        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            stableGutter: true
            revealFocus: true
            clip: true
            ColumnLayout {
                width: scroll.availableWidth
                spacing: 11
                enabled: !panel.busy && panel.accessibleSession
                Line {
                    visible: !panel.accessibleSession
                    text: qsTr("Unlock the desktop to use Secret Folder.")
                }
                Line {
                    visible: panel.phase === "pending"
                    text: qsTr("Close documents in other applications. Files will retry until storage confirms the lock.")
                }
                ColumnLayout {
                    visible: panel.setup && !panel.page
                    Layout.fillWidth: true
                    spacing: 10
                    Line {
                        text: qsTr("Store private documents in a local LUKS2 container. Files keeps them out of search, recent files and previews.")
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Line { text: qsTr("Reserved space (MiB)") }
                        ShellSpinBox {
                            id: capacity
                            objectName: "secretCapacity"
                            from: 64
                            to: 65536
                            stepSize: 64
                            value: 512
                            editable: true
                            Accessible.name: qsTr("Reserved space in MiB")
                        }
                    }
                    ShellCheckBox {
                        id: hardware
                        objectName: "secretHardware"
                        text: qsTr("Require this TPM 2.0 as well as a password")
                        enabled: !!panel.vault?.tpmAvailable
                    }
                    Line {
                        text: !panel.vault?.available ? qsTr("Setup requires UDisks2 with LUKS2 and ext4 support.")
                            : hardware.checked ? qsTr("A TPM reset or hardware replacement requires the offline recovery key.")
                            : panel.vault.tpmAvailable ? qsTr("Password protection works independently of this computer.")
                            : qsTr("No supported TPM is available. Password protection works on its own.")
                    }
                    ShellButton {
                        objectName: "restoreSecretBackup"
                        text: qsTr("Restore encrypted backup…")
                        enabled: !!panel.vault?.available
                        onClicked: {
                            input.restoring = true;
                            input.open();
                        }
                    }
                }
                Line {
                    visible: panel.page === "key"
                    text: qsTr("Write this key down and keep it offline. Anyone with the key can unlock the folder. You’ll enter it on the next screen.")
                }
                Line {
                    id: recoveryText
                    objectName: "secretRecovery"
                    visible: panel.page === "key" && panel.accessibleSession
                    font.family: "monospace"
                    font.pixelSize: 16
                    wrapMode: Text.WrapAnywhere
                    color: ShellTheme.onSurface
                    Accessible.name: qsTr("Private recovery key")
                }
                Line {
                    visible: panel.page === "restore"
                    text: qsTr("Use the recovery key from this backup. Restoring creates a new encrypted container and keeps your backup intact.")
                }
                Line {
                    visible: panel.page === "remove"
                    text: qsTr("This permanently deletes the encrypted container and every document inside. Make an encrypted backup first.")
                    color: ShellTheme.error
                }
                ShellCheckBox {
                    id: useRecovery
                    visible: panel.locked
                    objectName: "secretUseRecovery"
                    text: qsTr("Use recovery key")
                    onToggled: panel.clearPasswords()
                }
                PrivateField {
                    id: password
                    objectName: "secretPassword"
                    visible: panel.credentials
                    placeholderText: panel.confirming || panel.usingKey ? qsTr("Recovery key") : panel.changing ? qsTr("Current password") : qsTr("Password")
                }
                PrivateField {
                    id: newPassword
                    objectName: "secretNewPassword"
                    visible: panel.changing || panel.confirming
                    placeholderText: qsTr("New password · 12 characters or more")
                }
                PrivateField {
                    id: repeatPassword
                    objectName: "secretRepeat"
                    visible: newPassword.visible
                    placeholderText: qsTr("Confirm password")
                }
                ShellTextField {
                    id: confirmation
                    objectName: "secretDeleteConfirm"
                    visible: panel.page === "remove"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Type DELETE to remove the folder")
                    Accessible.name: placeholderText
                }
                GridLayout {
                    visible: panel.locked && !panel.page
                    Layout.fillWidth: true
                    columns: panel.width > 460 ? 2 : 1
                    ShellButton {
                        objectName: "secretChange"
                        text: qsTr("Change password…")
                        Layout.fillWidth: true
                        onClicked: { panel.clearPasswords(); panel.stepTo("change"); }
                    }
                    ShellButton {
                        objectName: "secretBackup"
                        text: qsTr("Encrypted backup…")
                        Layout.fillWidth: true
                        onClicked: { output.backup = true; output.open(); }
                    }
                    ShellButton {
                        objectName: "secretRemove"
                        text: qsTr("Remove folder…")
                        onClicked: { panel.clearPasswords(); panel.stepTo("remove"); }
                    }
                }
                Line {
                    visible: panel.documents && !panel.page
                    text: qsTr("Import copies a file here. The original stays where it is. Lock the folder when you finish.")
                }
                ListView {
                    id: list
                    objectName: "secretDocuments"
                    visible: panel.documents && !panel.page
                    Layout.fillWidth: true
                    Layout.preferredHeight: 152
                    clip: true
                    model: panel.vault?.items ?? []
                    ScrollBar.vertical: ShellScrollBar {}
                    delegate: ShellItemDelegate {
                        id: entry
                        required property var modelData
                        required property int index
                        width: list.width - 12
                        height: 44
                        selectedOption: list.currentIndex === index
                        onClicked: list.currentIndex = index
                        Accessible.name: modelData.name
                        contentItem: RowLayout {
                            Line {
                                text: entry.modelData.name
                                color: ShellTheme.onSurface
                                elide: Text.ElideMiddle
                                wrapMode: Text.NoWrap
                            }
                            Label {
                                color: ShellTheme.onSurfaceMuted
                                text: Qt.locale().formattedDataSize(entry.modelData.size)
                            }
                        }
                    }
                    Label {
                        visible: list.count === 0
                        anchors.centerIn: parent
                        text: qsTr("No documents yet")
                        color: ShellTheme.onSurfaceMuted
                    }
                    Keys.onReturnPressed: panel.decide("open")
                }
                GridLayout {
                    visible: panel.documents && !panel.page
                    Layout.fillWidth: true
                    columns: panel.width > 440 ? 4 : 2
                    ShellButton {
                        objectName: "secretImport"
                        text: qsTr("Import…")
                        Layout.fillWidth: true
                        onClicked: { input.restoring = false; input.open(); }
                    }
                    ShellButton {
                        text: qsTr("Open…")
                        Layout.fillWidth: true
                        enabled: !!panel.chosen
                        onClicked: panel.decide("open")
                    }
                    ShellButton {
                        text: qsTr("Export…")
                        Layout.fillWidth: true
                        enabled: !!panel.chosen
                        onClicked: panel.decide("export")
                    }
                    ShellButton {
                        text: qsTr("Delete…")
                        Layout.fillWidth: true
                        enabled: !!panel.chosen
                        onClicked: panel.decide("delete")
                    }
                }
                Line {
                    visible: panel.documents && !!panel.selected
                    text: panel.selected
                    wrapMode: Text.WrapAnywhere
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                }
                Line {
                    visible: panel.documents && !!panel.page
                    text: panel.page === "open" ? qsTr("The external application can retain copies or history. Close it before locking Secret Folder.")
                        : panel.page === "export" ? qsTr("This creates an unencrypted copy outside Secret Folder. Use a new filename.")
                        : qsTr("Permanently delete this document? It will not go to Trash.")
                }
                ShellButton {
                    visible: panel.documents && !!panel.selected
                    text: panel.page === "open" ? qsTr("Open externally") : panel.page === "export" ? qsTr("Choose destination…") : qsTr("Delete permanently")
                    onClicked: {
                        if (panel.page === "open")
                            panel.vault.openFile(panel.selected);
                        else if (panel.page === "export") {
                            output.backup = false;
                            output.open();
                        } else if (panel.page === "delete")
                            panel.vault.removeFile(panel.selected, panel.selectedVersion);
                    }
                }
            }
        }
        Line {
            visible: !!text
            text: panel.busy ? qsTr("Working…") : panel.vault?.error || panel.note
            color: panel.vault?.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            Accessible.role: Accessible.AlertMessage
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.fillWidth: true
            ShellButton {
                objectName: "closeSecret"
                enabled: !panel.busy
                text: panel.page ? qsTr("Back") : qsTr("Close")
                onClicked: {
                    if (panel.page)
                        panel.clearForm();
                    else
                        panel.close();
                }
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                objectName: "refreshSecret"
                visible: !panel.page && panel.phase !== "pending"
                enabled: !panel.busy
                text: qsTr("Refresh")
                onClicked: panel.vault.refresh()
            }
            ShellButton {
                objectName: "secretLock"
                visible: panel.documents || panel.phase === "pending"
                enabled: !panel.busy
                highlighted: true
                text: panel.documents ? qsTr("Lock") : qsTr("Retry")
                onClicked: panel.vault.lock()
            }
            ShellButton {
                id: submitButton
                objectName: "secretSubmit"
                highlighted: true
                visible: panel.locked || panel.setup
                text: panel.changing ? qsTr("Change") : panel.page === "remove" ? qsTr("Delete")
                    : panel.page === "restore" ? qsTr("Restore") : panel.locked ? qsTr("Unlock")
                    : panel.confirming ? qsTr("Create") : qsTr("Next")
                enabled: panel.accessibleSession && !panel.busy && (panel.locked || !!panel.vault?.available)
                    && (!panel.credentials || !!password.text)
                    && (!(panel.changing || panel.confirming) || panel.passwordReady)
                    && (panel.page !== "remove" || confirmation.text === "DELETE")
                onClicked: {
                    if (panel.setup && !panel.page) {
                        recoveryText.text = panel.vault.generateRecovery();
                        if (recoveryText.text)
                            panel.stepTo("key");
                    } else if (panel.page === "key") {
                        recoveryText.text = "";
                        panel.stepTo("verify");
                    } else {
                        panel.submit();
                    }
                }
            }
        }
    }
}
