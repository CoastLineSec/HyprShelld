pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var library
    property string noteId: ""
    property string version: ""
    property string noteTitle: ""
    property string folderName: ""
    property string tagName: ""
    property string sort: "recent"
    property string failure: ""
    readonly property bool filing: !!noteId
    readonly property bool namedFolder: !!folderName && folderName !== "*"

    objectName: "noteOrganization"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(484, parent.width - 24)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: filing ? qsTr("Organize Note") : qsTr("Sort and Filter")

    function browse() {
        noteId = "";
        folderName = library.folderFilter;
        tagName = library.tagFilter;
        pictures.checked = library.picturesOnly;
        sort = library.sortOrder;
        failure = "";
        open();
    }

    function fileNote(id: string, revision: string, name: string, folder: string, tags: list<string>) {
        noteId = id;
        version = revision;
        noteTitle = name;
        folderName = folder;
        tagInput.text = tags.join(", ");
        failure = "";
        open();
    }

    function submit() {
        const ok = filing
            ? library.organize(noteId, version, folderName, tagInput.text.split(",").map(t => t.trim()).filter(t => !!t))
            : library.setView(folderName, tagName, pictures.checked, sort);
        if (ok) {
            accept();
        } else {
            failure = library.error;
            library.clearError();
        }
    }

    onOpened: folderPicker.forceActiveFocus()
    Connections {
        target: dialog.library
        function onCollectionChanged() {
            manage.close();
            dialog.close();
        }
    }

    component Caption: Label {
        Layout.preferredWidth: 52
        color: ShellTheme.onSurface
    }

    component Picker: ShellComboBox {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textRole: "label"
    }

    contentItem: ColumnLayout {
        spacing: 6
        Label {
            visible: dialog.filing
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: dialog.noteTitle
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
        }
        RowLayout {
            Caption { text: qsTr("Folder") }
            Picker {
                id: folderPicker
                objectName: "noteFolder"
                Accessible.name: qsTr("Folder")
                model: (dialog.filing ? [{label: qsTr("Unfiled"), value: ""}]
                                      : [{label: qsTr("All folders"), value: ""}, {label: qsTr("Unfiled"), value: "*"}])
                    .concat(dialog.library.folders.map(f => ({label: f, value: f})))
                currentIndex: model.findIndex(option => option.value === dialog.folderName)
                onActivated: index => dialog.folderName = model[index].value
            }
            ShellToolButton {
                objectName: "newNoteFolder"
                text: qsTr("New")
                Accessible.name: qsTr("New folder")
                onClicked: manage.edit(false, "")
            }
            ShellToolButton {
                objectName: "editNoteFolder"
                visible: !dialog.filing
                enabled: dialog.namedFolder
                text: qsTr("Edit")
                Accessible.name: qsTr("Edit folder")
                onClicked: manage.edit(false, dialog.folderName)
            }
        }
        RowLayout {
            visible: !dialog.filing
            Caption { text: qsTr("Tag") }
            Picker {
                objectName: "noteTagFilter"
                Accessible.name: qsTr("Tag")
                model: [{label: qsTr("All tags"), value: ""}].concat(dialog.library.tags.map(t => ({label: "#" + t, value: t})))
                currentIndex: model.findIndex(option => option.value === dialog.tagName)
                onActivated: index => dialog.tagName = model[index].value
            }
            ShellToolButton {
                objectName: "editNoteTag"
                enabled: !!dialog.tagName
                text: qsTr("Edit")
                Accessible.name: qsTr("Edit tag")
                onClicked: manage.edit(true, dialog.tagName)
            }
        }
        RowLayout {
            visible: dialog.filing
            Caption { text: qsTr("Tags") }
            ShellTextField {
                id: tagInput
                objectName: "noteTags"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                placeholderText: qsTr("Travel, Family")
                Accessible.name: qsTr("Tags separated by commas")
                onAccepted: dialog.submit()
            }
        }
        Picker {
            objectName: "addNoteTag"
            visible: dialog.filing && dialog.library.tags.length > 0
            Layout.leftMargin: 57
            Accessible.name: qsTr("Add existing tag")
            model: [{label: qsTr("Add existing tag…")}].concat(dialog.library.tags.map(t => ({label: "#" + t, value: t})))
            onActivated: index => {
                if (index > 0) {
                    const previous = tagInput.text.trim();
                    tagInput.text = previous + (previous && !previous.endsWith(",") ? ", " : "") + model[index].value;
                    currentIndex = 0;
                    tagInput.forceActiveFocus();
                }
            }
        }
        RowLayout {
            visible: !dialog.filing
            Caption { text: qsTr("Sort") }
            Picker {
                objectName: "noteSort"
                Accessible.name: qsTr("Sort notes")
                model: [{label: qsTr("Recently updated"), value: "recent"},
                        {label: qsTr("Oldest updated"), value: "oldest"},
                        {label: qsTr("Title A–Z"), value: "title"},
                        {label: qsTr("Title Z–A"), value: "title-desc"}]
                currentIndex: model.findIndex(option => option.value === dialog.sort)
                onActivated: index => dialog.sort = model[index].value
            }
        }
        ShellCheckBox {
            id: pictures
            objectName: "notesWithPictures"
            visible: !dialog.filing
            text: qsTr("With pictures only")
            Layout.leftMargin: 57
        }
        Label {
            objectName: "organizationMessage"
            Layout.fillWidth: true
            visible: !!dialog.failure || dialog.filing
            text: dialog.failure || qsTr("Separate tags with commas. Folders and tags stay on this computer.")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: dialog.failure ? ShellTheme.error : ShellTheme.onSurfaceMuted
        }
        RowLayout {
            ShellToolButton {
                objectName: "resetNoteFilters"
                visible: !dialog.filing
                text: qsTr("Reset")
                onClicked: {
                    dialog.folderName = "";
                    dialog.tagName = "";
                    dialog.sort = "recent";
                    pictures.checked = false;
                    dialog.failure = "";
                }
            }
            Item { Layout.fillWidth: true }
            ShellButton { text: qsTr("Cancel"); onClicked: dialog.reject() }
            ShellButton {
                objectName: "applyOrganization"
                highlighted: true
                text: dialog.filing ? qsTr("Save") : qsTr("Apply")
                onClicked: dialog.submit()
            }
        }
    }

    ShellAppDialog {
        id: manage
        property bool tag: false
        property bool removing: false
        property string previous: ""
        property string failure: ""

        objectName: "manageNoteLabel"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: removing ? (tag ? qsTr("Remove Tag?") : qsTr("Remove Folder?"))
            : !previous ? qsTr("New Folder") : tag ? qsTr("Edit Tag") : qsTr("Edit Folder")

        function edit(isTag: bool, name: string) {
            tag = isTag;
            previous = name;
            input.text = name;
            removing = false;
            failure = "";
            open();
        }

        function submit() {
            const name = removing ? "" : input.text.trim();
            if (!removing && !name)
                return;
            if (!dialog.library.changeLabel(tag, previous, name)) {
                failure = dialog.library.error;
                dialog.library.clearError();
                return;
            }
            if (tag)
                dialog.tagName = name.replace(/^#\s*/, "").normalize();
            else
                dialog.folderName = name.normalize();
            dialog.failure = "";
            accept();
        }

        onOpened: {
            input.forceActiveFocus();
            input.selectAll();
        }

        contentItem: ColumnLayout {
            spacing: 10
            ShellTextField {
                id: input
                objectName: "noteLabelName"
                Layout.fillWidth: true
                visible: !manage.removing
                Accessible.name: manage.tag ? qsTr("Tag name") : qsTr("Folder name")
                placeholderText: Accessible.name
                onAccepted: manage.submit()
            }
            Label {
                objectName: "noteLabelMessage"
                Layout.fillWidth: true
                text: manage.failure || (manage.removing
                    ? qsTr("Remove “%1” from this collection? All notes will be kept.").arg(manage.previous)
                    : manage.previous ? qsTr("Changes apply to every note in this collection.")
                    : qsTr("This folder will be created on this computer."))
                color: manage.failure ? ShellTheme.error : ShellTheme.onSurfaceMuted
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            RowLayout {
                ShellToolButton {
                    objectName: "removeNoteLabel"
                    visible: !!manage.previous && !manage.removing
                    text: qsTr("Remove")
                    onClicked: {
                        manage.failure = "";
                        manage.removing = true;
                        cancel.forceActiveFocus();
                    }
                }
                Item { Layout.fillWidth: true }
                ShellButton { id: cancel; text: qsTr("Cancel"); onClicked: manage.reject() }
                ShellButton {
                    objectName: "confirmNoteLabel"
                    highlighted: !manage.removing
                    enabled: manage.removing || !!input.text.trim()
                    text: manage.removing ? qsTr("Remove") : manage.previous ? qsTr("Rename") : qsTr("Create")
                    onClicked: manage.submit()
                }
            }
        }
    }
}
