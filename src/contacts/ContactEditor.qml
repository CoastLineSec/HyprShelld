pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    property var original: null
    property bool company: false
    property bool dirty: false
    readonly property bool tooLong: notes.length > 8192 || addresses.tooLong
    signal saveRequested()
    signal cancelRequested()
    spacing: ControlMetrics.panelGap

    function load(card) {
        original = card;
        company = card?.company || false;
        favorite.checked = card?.favorite || false;
        firstName.text = card?.firstName || "";
        lastName.text = card?.lastName || "";
        organization.text = card?.organization || "";
        jobTitle.text = card?.jobTitle || "";
        notes.text = card?.notes || "";
        emails.load(card?.emails || []);
        phones.load(card?.phones || []);
        addresses.load(card?.addresses || []);
        dirty = false;
        (scroll.contentItem as Flickable).contentY = 0;
        if (visible)
            (company ? organization : firstName).forceActiveFocus(Qt.ShortcutFocusReason);
    }

    function value() {
        const card = {
            revision: original?.revision || 0, company: company, favorite: favorite.checked,
            firstName: firstName.text, lastName: lastName.text, organization: organization.text,
            jobTitle: jobTitle.text, notes: notes.text,
            emails: emails.values(), phones: phones.values(), addresses: addresses.values()
        };
        if (original)
            card.id = original.id;
        return card;
    }

    component Heading: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
        Accessible.role: Accessible.Heading
    }

    component NameField: ShellTextField {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        maximumLength: 256
        Accessible.name: placeholderText
        onTextEdited: root.dirty = true
    }

    component Fields: ColumnLayout {
        id: fields

        required property string key
        required property string title
        required property string placeholder
        required property string initialLabel
        required property int limit
        property bool multiline: false
        property bool tooLong: false
        Layout.fillWidth: true
        spacing: 6

        function focusEntry(item: var) {
            if (item)
                item.focusValue();
        }

        function load(rows) {
            entries.clear();
            for (const item of rows)
                entries.append({caption: item.label, content: item.value});
            if (rows.length === 0)
                entries.append({caption: initialLabel, content: ""});
            tooLong = false;
        }

        function values() {
            const result = [];
            for (let i = 0; i < entries.count; ++i) {
                const item = entries.get(i);
                if (item.content.trim())
                    result.push({label: item.caption, value: item.content});
            }
            return result;
        }

        function markChanged() {
            root.dirty = true;
            if (multiline)
                tooLong = values().some(item => item.value.length > limit);
        }

        ListModel { id: entries }
        RowLayout {
            Layout.fillWidth: true
            Heading { text: fields.title }
            ShellButton {
                objectName: fields.key + "Add"
                text: qsTr("Add")
                Accessible.name: qsTr("Add %1").arg(fields.placeholder)
                implicitWidth: Math.max(62, implicitContentWidth + 22)
                enabled: entries.count < 32
                onClicked: {
                    entries.append({caption: fields.initialLabel, content: ""});
                    fields.focusEntry(rows.itemAt(entries.count - 1));
                }
            }
        }
        Repeater {
            id: rows
            model: entries
            delegate: GridLayout {
                id: row

                required property int index
                required property string caption
                required property string content
                readonly property bool stack: fields.multiline || fields.width < 420
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                columns: stack ? 2 : 3
                columnSpacing: 6
                rowSpacing: 5

                function focusValue() {
                    (fields.multiline ? address : single).forceActiveFocus(Qt.ShortcutFocusReason);
                }

                ShellTextField {
                    objectName: fields.key + "Label" + row.index
                    Layout.fillWidth: row.stack
                    Layout.preferredWidth: 110
                    Layout.minimumWidth: 0
                    placeholderText: qsTr("Label")
                    Accessible.name: qsTr("%1 label %2").arg(fields.placeholder).arg(row.index + 1)
                    maximumLength: 64
                    text: row.caption
                    onTextEdited: {
                        entries.setProperty(row.index, "caption", text);
                        fields.markChanged();
                    }
                }
                ShellTextField {
                    id: single
                    visible: !fields.multiline
                    objectName: visible ? fields.key + "Value" + row.index : ""
                    Layout.row: row.stack ? 1 : 0
                    Layout.column: row.stack ? 0 : 1
                    Layout.columnSpan: row.stack ? 2 : 1
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    placeholderText: fields.placeholder
                    Accessible.name: qsTr("%1 %2").arg(fields.placeholder).arg(row.index + 1)
                    maximumLength: fields.limit
                    text: row.content
                    onTextEdited: {
                        entries.setProperty(row.index, "content", text);
                        fields.markChanged();
                    }
                }
                ShellButton {
                    objectName: fields.key + "Remove" + row.index
                    Layout.row: 0
                    Layout.column: row.stack ? 1 : 2
                    implicitWidth: 40
                    text: "−"
                    font.pixelSize: 18
                    Accessible.name: qsTr("Remove %1 %2").arg(fields.placeholder).arg(row.index + 1)
                    onClicked: {
                        entries.remove(row.index);
                        fields.markChanged();
                    }
                }
                ShellTextArea {
                    id: address
                    visible: fields.multiline
                    objectName: visible ? fields.key + "Value" + row.index : ""
                    Layout.row: 1
                    Layout.column: 0
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.minimumHeight: 70
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    placeholderText: fields.placeholder
                    Accessible.name: qsTr("%1 %2").arg(fields.placeholder).arg(row.index + 1)
                    text: row.content
                    onTextChanged: {
                        if (fields.multiline && row.index >= 0 && text !== row.content) {
                            entries.setProperty(row.index, "content", text);
                            fields.markChanged();
                        }
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Heading {
            text: root.original ? qsTr("Edit contact") : qsTr("New contact")
            font.pixelSize: ControlMetrics.precise ? 16 : 19
        }
        ShellButton {
            objectName: "contactsCancel"
            text: qsTr("Cancel")
            implicitWidth: Math.max(76, implicitContentWidth + 22)
            onClicked: root.cancelRequested()
        }
        ShellButton {
            objectName: "contactsSave"
            text: qsTr("Save")
            implicitWidth: Math.max(72, implicitContentWidth + 22)
            highlighted: true
            enabled: !root.tooLong
            onClicked: root.saveRequested()
        }
    }
    Label {
        Layout.fillWidth: true
        visible: root.tooLong
        color: ShellTheme.error
        wrapMode: Text.Wrap
        text: notes.length > 8192 ? qsTr("Shorten the note to 8,192 characters.")
            : qsTr("Shorten each address to 2,048 characters.")
    }
    ShellScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        clip: true
        revealFocus: true
        stableGutter: true
        ColumnLayout {
            width: scroll.availableWidth
            spacing: ControlMetrics.panelGap + 3
            ShellChoice {
                objectName: "contactType"
                Layout.fillWidth: true
                model: [qsTr("Person"), qsTr("Company")]
                Accessible.name: qsTr("Contact type")
                currentIndex: root.company ? 1 : 0
                onActivated: index => {
                    root.company = index === 1;
                    root.dirty = true;
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("On This Device")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                ShellCheckBox {
                    id: favorite
                    objectName: "contactFavorite"
                    text: qsTr("Favorite")
                    onToggled: root.dirty = true
                }
            }
            NameField {
                id: organization
                objectName: "contactOrganization"
                placeholderText: qsTr("Organization")
            }
            RowLayout {
                Layout.fillWidth: true
                NameField {
                    id: firstName
                    objectName: "contactFirstName"
                    placeholderText: qsTr("First name")
                }
                NameField {
                    id: lastName
                    objectName: "contactLastName"
                    placeholderText: qsTr("Last name")
                }
            }
            NameField {
                id: jobTitle
                objectName: "contactJobTitle"
                placeholderText: qsTr("Job title")
            }
            Fields {
                id: emails
                key: "contactEmails"
                title: qsTr("Email")
                placeholder: qsTr("Email address")
                initialLabel: qsTr("Personal")
                limit: 254
            }
            Fields {
                id: phones
                key: "contactPhones"
                title: qsTr("Phone")
                placeholder: qsTr("Phone number")
                initialLabel: qsTr("Mobile")
                limit: 128
            }
            Fields {
                id: addresses
                key: "contactAddresses"
                title: qsTr("Addresses")
                placeholder: qsTr("Postal address")
                initialLabel: qsTr("Home")
                limit: 2048
                multiline: true
            }
            Heading { text: qsTr("Notes") }
            ShellTextArea {
                id: notes
                objectName: "contactNotes"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 100
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                Accessible.name: qsTr("Notes")
                onTextChanged: root.dirty = true
            }
        }
    }
}
