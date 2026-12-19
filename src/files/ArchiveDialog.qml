pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog
    required property var files
    required property FileBrowser listing
    property var worker
    property bool creating: false
    property var sources: []
    property var folder: ({})
    readonly property bool busy: !!worker?.busy
    readonly property string error: worker?.error ?? ""
    readonly property bool listed: !!worker?.total
    objectName: "archiveDialog"
    title: creating ? qsTr("Create ZIP archive") : qsTr("ZIP archive")
    width: Math.min(544, parent.width - 24)
    height: Math.min(creating ? 420 : 524, parent.height - 24)
    anchors.centerIn: parent
    focus: true
    modal: true
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    Component.onCompleted: worker = files.archive(dialog)
    onClosed: {
        sources = [];
        folder = {};
        clearError();
        listing.focusView();
    }

    function clearError() { worker?.clearError(); }
    function create() { begin(true); }
    function browse() { begin(false); }
    function begin(compress) {
        if (busy || visible || !worker)
            return;
        sources = files.sources(listing.rows);
        if (!sources.length)
            return;
        folder = files.destination(-1);
        if (!folder.path)
            return;
        creating = compress;
        clearError();
        const selected = sources[0].path.split("/").pop();
        const base = sources.length === 1 ? selected : qsTr("Archive");
        name.text = creating ? base + ".zip" : base.replace(/\.zip$/i, "") || qsTr("Extracted");
        open();
        if (creating) {
            name.forceActiveFocus();
            name.select(0, base.length);
        } else {
            worker.browse(sources[0]);
        }
    }
    function save() {
        if (!commit.enabled)
            return;
        if (creating)
            worker.create(sources, folder, name.text);
        else
            worker.extract(sources[0], folder, name.text);
    }

    Connections {
        target: dialog.worker ?? null
        function onSaved() {
            dialog.files.refresh();
            dialog.accept();
        }
    }

    component Line: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
        color: ShellTheme.onSurface
    }

    contentItem: ColumnLayout {
        spacing: 8
        Line {
            text: {
                if (dialog.busy)
                    return qsTr("Working…");
                if (dialog.creating)
                    return qsTr("Selected items · %1").arg(dialog.sources.length);
                if (!dialog.listed)
                    return qsTr("Contents unavailable");
                return qsTr("%1 entries · %2 unpacked").arg(dialog.worker.items.length).arg(dialog.worker.total);
            }
            font.weight: Font.DemiBold
        }
        ListView {
            id: entries
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: dialog.creating ? dialog.sources : dialog.worker?.items ?? []
            ScrollBar.vertical: ShellScrollBar {}
            delegate: RowLayout {
                id: row
                required property var modelData
                required property int index
                objectName: "archiveEntry-" + index
                width: entries.width - 14
                height: 32
                FileIcon {
                    name: row.modelData.folder ? "folder" : "file"
                    link: !!row.modelData.link
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                }
                Line {
                    text: dialog.creating ? row.modelData.path.split("/").pop() : row.modelData.path
                }
                Label {
                    visible: !dialog.creating
                    text: String(row.modelData.size ?? "")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                }
            }
        }
        Line {
            text: dialog.creating ? qsTr("Save in %1").arg(dialog.folder.path || "")
                : qsTr("Extract into a new folder in %1").arg(dialog.folder.path || "")
            color: ShellTheme.onSurfaceMuted
            visible: dialog.creating || dialog.listed
        }
        ShellTextField {
            id: name
            objectName: "archiveName"
            Layout.fillWidth: true
            visible: dialog.creating || dialog.listed
            enabled: !dialog.busy
            placeholderText: dialog.creating ? qsTr("Archive name") : qsTr("New folder name")
            Accessible.name: placeholderText
            onTextEdited: dialog.clearError()
            onAccepted: dialog.save()
        }
        Line {
            objectName: "archiveError"
            text: dialog.error
            visible: text.length > 0
            wrapMode: Text.Wrap
            maximumLineCount: 3
            color: ShellTheme.error
            Accessible.role: Accessible.AlertMessage
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            ShellButton {
                objectName: "archiveCancel"
                text: dialog.busy || dialog.creating ? qsTr("Cancel") : qsTr("Close")
                onClicked: {
                    if (dialog.busy)
                        dialog.worker.cancel();
                    else
                        dialog.reject();
                }
            }
            ShellButton {
                id: commit
                objectName: "archiveCommit"
                text: dialog.creating ? qsTr("Create") : qsTr("Extract")
                enabled: !dialog.busy && !!name.text.trim() && (dialog.creating || dialog.listed)
                highlighted: true
                onClicked: dialog.save()
            }
        }
    }
}
