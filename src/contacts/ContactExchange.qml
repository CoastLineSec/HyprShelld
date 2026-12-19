pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var exchange
    readonly property bool active: visible || filePicker.visible || savePicker.visible || working
    readonly property bool working: !!exchange?.busy
    property string page: "files"
    property string status: ""
    property string error: ""
    property bool refreshOnClose: false
    property bool restoring: false
    property url destination
    property int version: 4
    property var choices: []
    property var included: []
    property var cards: []
    property var duplicates: []
    property int current: 0
    property int restoreCount: 0
    readonly property int matches: duplicates.filter(Boolean).length
    readonly property int incoming: cards.length - (skip.checked ? matches : 0)
    readonly property var currentCard: cards[current] || null
    readonly property var selected: choices.filter((item, i) => included[i])
    readonly property bool identified: selected.some(entry => ["firstName", "lastName", "organization", "phones", "emails"].includes(entry.key)
        || ["prefix", "middleName", "suffix", "nickname"].includes(entry.kind))
    signal changed()

    objectName: "contactExchange"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    closePolicy: working ? Popup.NoAutoClose : Popup.CloseOnEscape
    width: Math.min(560, parent ? parent.width - 24 : 560)
    height: Math.min(page === "share" || page === "import" ? 620 : 420, parent ? parent.height - 24 : 620)
    title: page === "share" ? qsTr("Share a contact")
        : page === "import" ? qsTr("Review contacts")
        : page === "backup" ? qsTr("Back up contacts")
        : page === "restore" ? qsTr("Review backup")
        : qsTr("Contact files")

    function showFiles() {
        if (!exchange || active)
            return;
        page = "files";
        open();
    }

    function share(card) {
        if (!exchange || active || !card || card.deleted)
            return;
        page = "share";
        choices = fieldsFor(card);
        included = choices.map(item => item.preferred);
        open();
    }

    function pick(restore) {
        restoring = restore;
        error = "";
        filePicker.open();
    }

    function write(replace) {
        if (!visible || working)
            return;
        error = "";
        if (page === "backup")
            exchange.backup(destination, replace);
        else if (page === "share")
            finish("share", exchange.saveCard(destination, filteredCard(), version, replace));
    }

    function done(message) {
        page = "done";
        status = message;
        error = "";
        cards = [];
        choices = [];
    }

    function finish(action, result) {
        if (!visible) {
            if (action !== "previewImport")
                return;
            page = "files";
            open();
        }
        if (result.exists && (action === "backup" || action === "share")) {
            conflict.open();
            return;
        }
        if (!result.ok) {
            error = result.error || qsTr("The operation could not be completed.");
            if (action !== "email" && action !== "backup" && action !== "share")
                page = "files";
            return;
        }

        error = "";
        if (action === "previewImport") {
            current = 0;
            cards = result.cards || [];
            duplicates = result.duplicates || [];
            status = result.warning || "";
            skip.checked = true;
            page = "import";
        } else if (action === "previewRestore") {
            restoreCount = result.total;
            acknowledge.checked = false;
            page = "restore";
        } else if (action === "import" || action === "restoreBackup") {
            refreshOnClose = true;
            done(action === "import" ? qsTr("Contacts imported on this device · %1").arg(result.imported)
                : qsTr("Your local address book was restored."));
        } else if (action === "email") {
            done(qsTr("Review the attachment in Emaild. No message has been sent."));
        } else if (action === "backup" || action === "share") {
            done(action === "backup" ? qsTr("The backup was saved.") : qsTr("The vCard was saved."));
        }
    }

    onPageChanged: if (scroll.contentItem) (scroll.contentItem as Flickable).contentY = 0
    onClosed: {
        if (exchange)
            exchange.cancel();
        cards = [];
        duplicates = [];
        choices = [];
        included = [];
        error = "";
        destination = "";
        status = "";
        version = 4;
        page = "files";
        if (refreshOnClose) {
            refreshOnClose = false;
            dialog.changed();
        }
    }
    Connections {
        target: dialog.exchange
        function onFinished(action, result) { dialog.finish(action, result); }
    }

    Dialogs.FileDialog {
        id: filePicker
        objectName: "contactOpenFile"
        title: dialog.restoring ? qsTr("Choose a Contacts backup") : qsTr("Choose a vCard")
        options: Dialogs.FileDialog.DontResolveSymlinks
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: dialog.restoring ? [qsTr("Contacts backup (*.json)")] : [qsTr("vCards (*.vcf *.VCF *.vcard)")]
        onAccepted: {
            if (!dialog.visible || dialog.working || dialog.page !== "files")
                return;
            if (dialog.restoring)
                dialog.exchange.previewRestore(selectedFile);
            else
                dialog.exchange.previewImport(selectedFile);
        }
    }

    Dialogs.FileDialog {
        id: savePicker
        objectName: "contactSaveFile"
        title: dialog.page === "backup" ? qsTr("Save Contacts backup") : qsTr("Save vCard")
        options: Dialogs.FileDialog.DontConfirmOverwrite | Dialogs.FileDialog.DontResolveSymlinks
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: dialog.page === "backup" ? "json" : "vcf"
        nameFilters: dialog.page === "backup" ? [qsTr("Contacts backup (*.json)")] : [qsTr("vCard (*.vcf)")]
        onAccepted: {
            dialog.destination = selectedFile;
            dialog.write(false);
        }
    }

    ShellAppDialog {
        id: conflict
        objectName: "contactReplaceDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(440, parent ? parent.width - 36 : 440)
        height: Math.min(270, parent ? parent.height - 36 : 270)
        title: qsTr("Replace the existing file?")
        closePolicy: Popup.CloseOnEscape
        contentItem: Label {
            textFormat: Text.PlainText
            text: dialog.destination.toString()
            wrapMode: Text.Wrap
            elide: Text.ElideMiddle
            maximumLineCount: 4
            color: ShellTheme.onSurface
        }
        footer: RowLayout {
            Item { Layout.fillWidth: true }
            ShellButton { text: qsTr("Cancel"); onClicked: conflict.reject() }
            ShellButton {
                objectName: "contactReplace"
                text: qsTr("Replace")
                Layout.margins: conflict.padding
                onClicked: {
                    conflict.close();
                    dialog.write(true);
                }
            }
        }
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
        visible: !!text
    }

    component Heading: Caption {
        color: ShellTheme.onSurface
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }

    contentItem: ColumnLayout {
        enabled: !dialog.working
        spacing: ControlMetrics.panelGap
        Caption {
            objectName: "contactExchangeError"
            text: dialog.error
            color: ShellTheme.error
        }
        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            clip: true
            revealFocus: true
            stableGutter: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: scroll.availableWidth
                spacing: ControlMetrics.panelGap + 3
                ColumnLayout {
                    visible: dialog.page === "files"
                    Layout.fillWidth: true
                    spacing: 10
                    Heading { text: qsTr("On This Device") }
                    Caption { text: qsTr("Review vCards before adding people to your local address book.") }
                    ShellButton {
                        objectName: "contactsImport"
                        text: qsTr("Import vCards…")
                        highlighted: true
                        onClicked: dialog.pick(false)
                    }
                    Heading { text: qsTr("Local backups") }
                    Caption { text: qsTr("Keep a complete copy of your contacts and lists, or replace them from a saved backup.") }
                    RowLayout {
                        Layout.fillWidth: true
                        ShellButton {
                            objectName: "contactsBackup"
                            text: qsTr("Back up…")
                            onClicked: dialog.page = "backup"
                        }
                        ShellButton {
                            objectName: "contactsRestoreFile"
                            text: qsTr("Restore…")
                            onClicked: dialog.pick(true)
                        }
                    }
                }

                ColumnLayout {
                    visible: dialog.page === "backup"
                    Layout.fillWidth: true
                    Heading { text: qsTr("Keep this file private") }
                    Caption {
                        text: qsTr("Your backup includes all local cards, photos, private notes, lists, links, saved searches, My Card and contacts in Trash.")
                    }
                    Caption {
                        color: ShellTheme.warning
                        text: qsTr("The file is readable without a password. Save it in a private location. Use a vCard to share a contact.")
                    }
                }

                ColumnLayout {
                    visible: dialog.page === "restore"
                    Layout.fillWidth: true
                    Heading { text: qsTr("Contacts in this backup · %1").arg(dialog.restoreCount) }
                    Caption {
                        text: qsTr("Restoring replaces all local contacts, including Trash, notes, photos, lists, links, saved searches and My Card. Changes made since this backup will be lost.")
                    }
                    Caption {
                        color: ShellTheme.warning
                        text: qsTr("Back up the current address book first. This change cannot be undone.")
                    }
                    ShellCheckBox {
                        id: acknowledge
                        objectName: "contactsRestoreConfirm"
                        text: qsTr("Replace all local data")
                    }
                }

                ColumnLayout {
                    visible: dialog.page === "import"
                    Layout.fillWidth: true
                    Caption {
                        text: qsTr("New contacts will be added to On This Device. Existing contacts stay unchanged.")
                    }
                    Caption {
                        color: ShellTheme.warning
                        text: dialog.status
                    }
                    ShellCheckBox {
                        id: skip
                        objectName: "contactsSkipDuplicates"
                        visible: dialog.matches > 0
                        checked: true
                        text: qsTr("Skip possible duplicates (%1)").arg(dialog.matches)
                    }
                    Caption {
                        visible: !skip.checked && dialog.matches > 0
                        text: qsTr("Possible duplicates will be added as separate contacts.")
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: dialog.cards.length > 1
                        ShellButton {
                            objectName: "contactsPreviewPrevious"
                            text: qsTr("Previous")
                            enabled: dialog.current > 0
                            onClicked: --dialog.current
                        }
                        Heading {
                            horizontalAlignment: Text.AlignHCenter
                            text: qsTr("%1 of %2").arg(dialog.current + 1).arg(dialog.cards.length)
                        }
                        ShellButton {
                            objectName: "contactsPreviewNext"
                            text: qsTr("Next")
                            enabled: dialog.current + 1 < dialog.cards.length
                            onClicked: ++dialog.current
                        }
                    }
                    Caption {
                        visible: !!dialog.duplicates[dialog.current]
                        color: ShellTheme.warning
                        text: skip.checked ? qsTr("Possible duplicate · Skipped") : qsTr("Possible duplicate · Included")
                    }
                    Heading {
                        objectName: "contactsPreviewName"
                        text: dialog.currentCard?.displayName || ""
                    }
                    Repeater {
                        model: dialog.currentCard ? dialog.fieldsFor(dialog.currentCard) : []
                        ColumnLayout {
                            id: preview
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 3
                            Heading { text: preview.modelData.caption }
                            Caption { text: preview.modelData.value }
                            ContactAvatar {
                                visible: !!preview.modelData.image
                                name: ""
                                cardPhoto: preview.modelData.image || ""
                                size: 64
                            }
                        }
                    }
                }

                ColumnLayout {
                    visible: dialog.page === "share"
                    Layout.fillWidth: true
                    Heading { text: qsTr("Choose what to include") }
                    Caption {
                        text: qsTr("Only the checked details go into this file. Private notes, list membership and account information stay on this computer.")
                    }
                    ShellChoice {
                        objectName: "contactsVCardVersion"
                        Layout.fillWidth: true
                        model: [qsTr("vCard 4.0"), qsTr("vCard 3.0")]
                        currentIndex: dialog.version === 4 ? 0 : 1
                        Accessible.name: qsTr("vCard version")
                        onActivated: index => dialog.version = index === 0 ? 4 : 3
                    }
                    Caption {
                        text: !dialog.identified ? qsTr("Include a name, organization, email or phone number.")
                            : dialog.selected.some(entry => entry.key === "details")
                            ? qsTr("Some apps may skip custom fields or labels.") : ""
                    }
                    Repeater {
                        model: dialog.choices
                        RowLayout {
                            id: row
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            spacing: 8
                            ShellCheckBox {
                                objectName: "contactShareField" + row.index
                                Accessible.name: row.modelData.caption + " " + row.modelData.value
                                checked: !!dialog.included[row.index]
                                onToggled: {
                                    const next = dialog.included.slice();
                                    next[row.index] = checked;
                                    dialog.included = next;
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 2
                                Heading { text: row.modelData.caption }
                                Caption { text: row.modelData.value }
                                ContactAvatar {
                                    visible: !!row.modelData.image
                                    name: ""
                                    cardPhoto: row.modelData.image || ""
                                    size: 64
                                }
                            }
                        }
                    }
                }

                Caption {
                    visible: dialog.page === "done"
                    text: dialog.status
                    color: ShellTheme.onSurface
                }
            }
        }
    }

    footer: RowLayout {
        Item { Layout.fillWidth: true }
        BusyIndicator {
            running: dialog.working
            visible: running
            implicitHeight: 34
            implicitWidth: 34
        }
        ShellButton {
            objectName: "contactEmailShare"
            text: qsTr("Email…")
            visible: dialog.page === "share" && !!dialog.exchange?.sendCard
            enabled: !dialog.working && dialog.identified
            onClicked: dialog.exchange.sendCard(dialog.filteredCard(), dialog.version)
        }
        ShellButton {
            objectName: "contactExchangeCancel"
            text: dialog.page === "done" || dialog.page === "files" ? qsTr("Close") : qsTr("Cancel")
            enabled: !dialog.working
            Layout.margins: dialog.padding
            onClicked: dialog.close()
        }
        ShellButton {
            objectName: "contactExchangeApply"
            visible: dialog.page !== "done" && dialog.page !== "files"
            Layout.rightMargin: dialog.padding
            highlighted: true
            enabled: !dialog.working && (dialog.page === "restore" ? acknowledge.checked
                : dialog.page === "import" ? dialog.incoming > 0
                : dialog.page === "backup" || dialog.identified)
            text: dialog.page === "restore" ? qsTr("Restore backup")
                : dialog.page === "import" ? qsTr("Import (%1)").arg(dialog.incoming)
                : dialog.page === "backup" ? qsTr("Save backup…") : qsTr("Save vCard…")
            onClicked: {
                dialog.error = "";
                if (dialog.page === "restore")
                    dialog.exchange.applyRestore();
                else if (dialog.page === "import")
                    dialog.exchange.applyImport(skip.checked);
                else
                    savePicker.open();
            }
        }
    }

    // Only allowlisted values reach the writer. In particular, a saved display
    // name can itself contain a phone number or email that was deselected.
    function fieldsFor(card) {
        const rows = [];
        const add = (key, caption, preferred) => {
            if (card[key])
                rows.push({key, caption, value: card[key], preferred, company: !!card.company});
        };
        add("firstName", qsTr("First name"), !card.company);
        add("lastName", qsTr("Last name"), !card.company);
        add("organization", qsTr("Organization"), !!card.company || !(card.firstName || card.lastName));
        add("jobTitle", qsTr("Job title"), false);
        const fields = { emails: qsTr("Email"), phones: qsTr("Phone"),
            addresses: qsTr("Address"), details: qsTr("Detail") };
        for (const key of Object.keys(fields)) {
            const values = card[key] || [];
            for (let i = 0; i < values.length; ++i) {
                const item = values[i];
                const label = item.label || item.type || "";
                const caption = label ? qsTr("%1 · %2").arg(fields[key]).arg(label) : fields[key];
                const preferred = i === 0 && (key === "emails" || key === "phones");
                rows.push({key, caption, label: item.label || "", kind: item.type || "",
                    value: item.value, preferred});
            }
        }
        if (card.photo)
            rows.push({key: "photo", caption: qsTr("Photo"), value: "", image: card.photo, preferred: false});
        add("notes", qsTr("Notes"), false);
        return rows;
    }

    function filteredCard() {
        const card = {emails: [], phones: [], addresses: [], details: []};
        for (const entry of selected) {
            if (entry.key === "details")
                card.details.push({type: entry.kind, label: entry.label, value: entry.value});
            else if (["emails", "phones", "addresses"].includes(entry.key))
                card[entry.key].push({label: entry.label, value: entry.value});
            else if (entry.key === "photo")
                card.photo = entry.image;
            else {
                card[entry.key] = entry.value;
                if (entry.key === "organization")
                    card.company = entry.company;
            }
        }
        return card;
    }
}
