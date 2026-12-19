pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    property var original: null
    property bool company: false
    property string onlineBook: ""
    property bool jmap: false
    property bool google: false
    property bool microsoft: false
    property bool dirty: false
    property var photoTool: null
    property string cardPhoto: ""
    readonly property bool pickingPhoto: photoPicker.busy
    readonly property var detailTypes: [
        {key: "nickname", title: qsTr("Nickname")},
        {key: "pronouns", title: qsTr("Pronouns")},
        {key: "birthday", title: qsTr("Birthday")},
        {key: "anniversary", title: qsTr("Anniversary")},
        {key: "otherDate", title: qsTr("Other date")},
        {key: "relationship", title: qsTr("Relationship")},
        {key: "website", title: qsTr("Website")},
        {key: "messaging", title: qsTr("Messaging")},
        {key: "social", title: qsTr("Social profile")},
        {key: "department", title: qsTr("Department")},
        {key: "role", title: qsTr("Role")},
        {key: "prefix", title: qsTr("Prefix")},
        {key: "middleName", title: qsTr("Middle name")},
        {key: "suffix", title: qsTr("Suffix")},
        {key: "previousFamilyName", title: qsTr("Previous family name")},
        {key: "phoneticFirstName", title: qsTr("Phonetic first name")},
        {key: "phoneticMiddleName", title: qsTr("Phonetic middle name")},
        {key: "phoneticLastName", title: qsTr("Phonetic last name")},
        {key: "phoneticOrganization", title: qsTr("Phonetic organization")},
        {key: "pronunciation", title: qsTr("Pronunciation")},
        {key: "custom", title: qsTr("Custom field")}
    ].filter(type => (!jmap && !google && !microsoft)
                  || ["nickname", "birthday", "website", "department", "prefix", "middleName", "suffix"].includes(type.key)
                  || ((google || jmap) && type.key === "anniversary")
                  || (jmap && ["pronouns", "role"].includes(type.key)) || (google && type.key === "relationship")
                  || (microsoft && ["phoneticFirstName", "phoneticLastName", "phoneticOrganization"].includes(type.key)))
    readonly property string fieldError: !microsoft ? ""
        : phones.overCapacity ? qsTr("Outlook accepts one mobile, two home and two work numbers.")
        : addresses.overCapacity ? qsTr("Choose a different address type. Outlook accepts one of each.")
        : details.values().some(row => row.type === "birthday" && !/^\d{4}-\d{2}-\d{2}$/.test(row.value))
            ? qsTr("Outlook birthdays need a full date including the year.") : ""
    readonly property bool tooLong: !!fieldError || notes.length > 8192 || privateNote.length > 8192 || addresses.tooLong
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
        privateNote.text = card?.privateNote || "";
        cardPhoto = card?.photo || "";
        detailType.currentIndex = 0;
        details.load(card?.details || []);
        lists.load((card?.lists || []).map(name => ({label: "", value: name})));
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
            jobTitle: jobTitle.text, notes: notes.text, privateNote: privateNote.text,
            photo: cardPhoto, details: details.values(), lists: lists.values().map(row => row.value),
            emails: emails.values(), phones: phones.values(), addresses: addresses.values()
        };
        if (onlineBook) {
            delete card.lists;
            delete card.favorite;
            delete card.privateNote;
        }
        if (jmap || google || microsoft)
            delete card.photo;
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
        property bool rich: false
        property bool listNames: false
        property var slotsByType: []
        property int maxItems: rich ? 64 : 32
        readonly property bool sortable: !rich && !listNames && !slotsByType.length && entries.count > 1
        readonly property bool canAdd: entries.count < maxItems
        readonly property bool overCapacity: slotsByType.length > 0 && slotsByType.some(slot =>
            values().filter(value => value.label === slot.key).length > slot.limit)
        property bool tooLong: false
        Layout.fillWidth: true
        spacing: 6

        function focusEntry(item: var) {
            if (item)
                item.focusValue();
        }

        function canAddDetail(kind: string): bool {
            if (!canAdd || !kind)
                return false;
            if (root.microsoft || (root.google && !["website", "relationship", "anniversary"].includes(kind))) {
                for (let i = 0; i < entries.count; ++i)
                    if (entries.get(i).kind === kind)
                        return false;
            }
            return true;
        }

        function add(caption, kind) {
            if (!canAdd)
                return;
            if (slotsByType.length) {
                const slot = slotsByType.find(option => {
                    let used = 0;
                    for (let i = 0; i < entries.count; ++i)
                        if (entries.get(i).caption === option.key) ++used;
                    return used < option.limit;
                });
                if (!slot) return;
                caption = slot.key;
            }
            entries.append({caption, content: "", kind});
            Qt.callLater(fields.focusEntry, rows.itemAt(entries.count - 1));
        }

        function load(rows) {
            entries.clear();
            for (const item of rows)
                entries.append({caption: item.label || "", content: item.value, kind: item.type || ""});
            if (rows.length === 0 && !rich && !listNames)
                entries.append({caption: initialLabel, content: "", kind: ""});
            tooLong = false;
        }

        function values() {
            const result = [];
            for (let i = 0; i < entries.count; ++i) {
                const item = entries.get(i);
                if (item.content.trim())
                    result.push(rich ? {type: item.kind, label: item.caption, value: item.content}
                        : {label: item.caption, value: item.content});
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
            visible: !fields.rich
            Heading { text: fields.sortable ? qsTr("%1 · First is preferred").arg(fields.title) : fields.title }
            ShellButton {
                objectName: fields.key + "Add"
                text: qsTr("Add")
                Accessible.name: qsTr("Add %1").arg(fields.placeholder)
                implicitWidth: Math.max(62, implicitContentWidth + 22)
                enabled: fields.canAdd
                onClicked: fields.add(fields.initialLabel, "")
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
                required property string kind
                readonly property bool date: kind === "birthday" || kind === "anniversary"
                readonly property bool stack: !fields.listNames && (fields.multiline || fields.width < (fields.sortable ? 505 : 420))
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                columns: stack ? 2 : 3
                columnSpacing: 6
                rowSpacing: 5

                function focusValue() {
                    (fields.multiline ? address : single).forceActiveFocus(Qt.ShortcutFocusReason);
                }

                ShellComboBox {
                    objectName: fields.key + "Type" + row.index
                    visible: fields.slotsByType.length > 0
                    Layout.row: 0
                    Layout.column: 0
                    Layout.fillWidth: row.stack
                    Layout.preferredWidth: 110
                    Layout.minimumWidth: 0
                    implicitHeight: 40
                    model: fields.slotsByType
                    textRole: "title"
                    currentIndex: fields.slotsByType.findIndex(slot => slot.key === row.caption)
                    Accessible.name: qsTr("%1 type %2").arg(fields.placeholder).arg(row.index + 1)
                    onActivated: index => {
                        entries.setProperty(row.index, "caption", fields.slotsByType[index].key);
                        fields.markChanged();
                    }
                }
                ShellTextField {
                    objectName: fields.key + "Label" + row.index
                    visible: !fields.listNames && !fields.slotsByType.length
                    Layout.row: 0
                    Layout.column: 0
                    Layout.fillWidth: row.stack
                    Layout.preferredWidth: 110
                    Layout.minimumWidth: 0
                    readOnly: fields.rich && (root.microsoft || (root.google && !["website", "relationship"].includes(row.kind)))
                    placeholderText: root.microsoft && fields.key === "contactEmails" ? qsTr("Display name")
                        : fields.rich && !row.caption
                        ? root.detailTypes.find(type => type.key === row.kind)?.title || qsTr("Label") : qsTr("Label")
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
                    Layout.column: fields.listNames || row.stack ? 0 : 1
                    Layout.columnSpan: row.stack ? 2 : 1
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    placeholderText: row.date ? (root.microsoft ? qsTr("YYYY-MM-DD") : qsTr("YYYY-MM-DD or --MM-DD"))
                        : fields.rich && row.caption ? row.caption : fields.placeholder
                    Accessible.name: qsTr("%1 %2").arg(placeholderText).arg(row.index + 1)
                    maximumLength: fields.limit
                    text: row.content
                    onTextEdited: {
                        entries.setProperty(row.index, "content", text);
                        fields.markChanged();
                    }
                }
                RowLayout {
                    Layout.row: 0
                    Layout.column: fields.listNames || row.stack ? 1 : 2
                    spacing: 3
                    ShellButton {
                        objectName: fields.key + "Up" + row.index
                        visible: fields.sortable
                        enabled: row.index > 0
                        implicitWidth: 37
                        text: "↑"
                        Accessible.name: qsTr("Move %1 %2 up").arg(fields.placeholder).arg(row.index + 1)
                        onClicked: {
                            entries.move(row.index, row.index - 1, 1);
                            fields.markChanged();
                        }
                    }
                    ShellButton {
                        objectName: fields.key + "Down" + row.index
                        visible: fields.sortable
                        enabled: row.index + 1 < entries.count
                        implicitWidth: 37
                        text: "↓"
                        Accessible.name: qsTr("Move %1 %2 down").arg(fields.placeholder).arg(row.index + 1)
                        onClicked: {
                            entries.move(row.index, row.index + 1, 1);
                            fields.markChanged();
                        }
                    }
                    ShellButton {
                        objectName: fields.key + "Remove" + row.index
                        implicitWidth: 37
                        text: "−"
                        font.pixelSize: 18
                        Accessible.name: qsTr("Remove %1 %2").arg(fields.placeholder).arg(row.index + 1)
                        onClicked: {
                            entries.remove(row.index);
                            fields.markChanged();
                        }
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
        text: root.fieldError || (notes.length > 8192 || privateNote.length > 8192 ? qsTr("Shorten each note to 8,192 characters.")
            : qsTr("Shorten each address to 2,048 characters."))
    }
    ShellScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        clip: true
        revealFocus: true
        // Newly added rows receive focus before their final geometry is known.
        onContentHeightChanged: if (activeFocus) Qt.callLater(scroll.revealKeyboardFocus)
        stableGutter: true
        ColumnLayout {
            width: scroll.availableWidth
            spacing: ControlMetrics.panelGap + 3
            ShellChoice {
                objectName: "contactType"
                visible: !root.google && !root.microsoft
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
                visible: !root.onlineBook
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
            Label {
                visible: root.jmap || root.google || root.microsoft
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                text: qsTr("The existing photo stays on the server. Contacts does not download it.")
                font.pixelSize: 13
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !!root.photoTool
                ContactAvatar {
                    name: [firstName.text, lastName.text].join(" ").trim() || organization.text
                    cardPhoto: root.cardPhoto
                    size: 48
                }
                ShellButton {
                    objectName: "contactPhotoPick"
                    text: root.cardPhoto ? qsTr("Change photo") : qsTr("Add photo")
                    onClicked: photoPicker.pick()
                }
                ShellButton {
                    objectName: "contactPhotoRemove"
                    text: qsTr("Remove")
                    Accessible.name: qsTr("Remove photo")
                    visible: !!root.cardPhoto
                    onClicked: {
                        root.cardPhoto = "";
                        root.dirty = true;
                    }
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
                initialLabel: root.microsoft ? "" : qsTr("Personal")
                maxItems: root.microsoft ? 3 : 32
                limit: 254
            }
            Fields {
                id: phones
                key: "contactPhones"
                title: qsTr("Phone")
                placeholder: qsTr("Phone number")
                initialLabel: root.microsoft ? "Mobile" : qsTr("Mobile")
                maxItems: root.microsoft ? 5 : 32
                slotsByType: root.microsoft ? [{key: "Mobile", title: qsTr("Mobile"), limit: 1},
                    {key: "Home", title: qsTr("Home"), limit: 2}, {key: "Work", title: qsTr("Work"), limit: 2}] : []
                limit: 128
            }
            Fields {
                id: addresses
                key: "contactAddresses"
                title: qsTr("Addresses")
                placeholder: qsTr("Postal address")
                initialLabel: root.microsoft ? "Home" : qsTr("Home")
                maxItems: root.microsoft ? 3 : 32
                slotsByType: root.microsoft ? [{key: "Home", title: qsTr("Home"), limit: 1},
                    {key: "Work", title: qsTr("Work"), limit: 1}, {key: "Other", title: qsTr("Other"), limit: 1}] : []
                limit: 2048
                multiline: true
            }
            Heading { text: qsTr("Details") }
            RowLayout {
                Layout.fillWidth: true
                ShellComboBox {
                    id: detailType
                    objectName: "contactDetailType"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    model: root.detailTypes
                    textRole: "title"
                    Accessible.name: qsTr("Type of field")
                }
                ShellButton {
                    objectName: "contactDetailAdd"
                    text: qsTr("Add field")
                    enabled: details.canAddDetail(root.detailTypes[detailType.currentIndex]?.key || "")
                    onClicked: {
                        const choice = root.detailTypes[detailType.currentIndex];
                        details.add(root.google || root.microsoft ? "" : choice.title, choice.key);
                    }
                }
            }
            Fields {
                id: details
                key: "contactDetails"
                rich: true
                title: qsTr("Details")
                placeholder: qsTr("Value")
                initialLabel: ""
                limit: 1024
            }
            Fields {
                id: lists
                visible: !root.onlineBook
                key: "contactLists"
                listNames: true
                title: qsTr("Lists")
                placeholder: qsTr("List name")
                initialLabel: ""
                limit: 64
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
            Heading { visible: !root.onlineBook; text: qsTr("Private note · On this device") }
            ShellTextArea {
                id: privateNote
                visible: !root.onlineBook
                objectName: "contactPrivateNote"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 90
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                placeholderText: qsTr("Never shared or synced")
                Accessible.name: qsTr("Private note")
                onTextChanged: root.dirty = true
            }
        }
    }

    PhotoDialog {
        id: photoPicker
        photoTool: root.photoTool
        onChosen: value => {
            if (root.visible && root.enabled) {
                root.cardPhoto = value;
                root.dirty = true;
            }
        }
    }
}
