pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: panel
    required property var client
    required property var files
    required property var opener
    required property var listing
    signal revealLocal(string path, var names)
    property var drive: null
    property var entries: []
    property var stack: []
    property var pending: []
    property string action
    property string message
    property var subject: null
    property string downloaded
    property bool openDownload: false
    property bool loaded: false
    readonly property var current: stack[stack.length - 1] ?? ({path: "/", id: ""})
    readonly property var selected: entries[list.currentIndex] ?? null
    readonly property bool locked: client.busy
    readonly property string label: drive ? drive.name + "  ·  " + providerName(drive.provider) : qsTr("Online drives")
    objectName: "driveDialog"
    title: label
    width: Math.min(760, parent.width - 20)
    height: Math.min(584, parent.height - 20)
    anchors.centerIn: parent
    modal: true
    focus: true
    closePolicy: locked ? Popup.NoAutoClose : Popup.CloseOnEscape

    function providerName(provider) {
        const names = {"google": "Google Drive", "microsoft": "OneDrive", "dropbox": "Dropbox",
            "nextcloud": "Nextcloud", "fastmail": "Fastmail", "mailbox": "mailbox.org",
            "synology": "Synology", "webdav": "WebDAV", "custom": "WebDAV"};
        return names[provider] ?? provider;
    }
    function describe(entry, fullPath) {
        if (!entry)
            return "";
        const name = fullPath ? entry.path : entry.name;
        return entry.duplicateName ? qsTr("%1  ·  ID %2").arg(name).arg(entry.id) : name;
    }
    function showDrives() {
        clearSelection();
        open();
        client.refresh();
    }
    function clearSelection() {
        action = "";
        message = "";
        entries = [];
        stack = [];
        loaded = false;
        drive = null;
        subject = null;
        list.currentIndex = -1;
    }
    function visit(folder) {
        if (locked || !folder)
            return;
        if (!drive) {
            drive = folder;
            load([]);
        } else if (!loaded || folder.downloadable === false) {
            return;
        } else if (folder.folder) {
            load(stack.concat([folder]));
        } else {
            prepare("open");
        }
    }
    function load(levels) {
        loaded = false;
        pending = levels;
        const row = levels[levels.length - 1] ?? {path: "/", id: ""};
        action = "";
        entries = [];
        client.request(drive, {operation: "list", path: row.path, id: row.id || "", folder: true});
    }
    function up() {
        if (stack.length)
            load(stack.slice(0, -1));
        else
            showDrives();
    }
    function localFile() {
        if (listing.row < 0 || listing.selected?.isFolder || listing.selected?.isLink)
            return null;
        return files.sources(listing.rows)[0];
    }
    function prepare(kind) {
        subject = kind === "upload" ? localFile() : selected;
        if (!subject && kind !== "mkdir")
            return;
        action = kind;
        message = "";
        field.text = kind === "mkdir" ? qsTr("New folder")
            : kind === "upload" ? subject.path.split("/").pop()
            : kind === "copy" || kind === "move" ? subject.path
            : kind === "open" || kind === "download" ? subject.name + (subject.exportExtension ? "." + subject.exportExtension : "")
            : subject.name;
        if (field.visible) {
            field.selectAll();
            field.forceActiveFocus();
        }
    }
    function submitOperation() {
        const op = action;
        const value = field.text;
        const targetPath = op === "move" || op === "copy";
        if (op !== "delete" && (!value.trim() || value === "." || value === ".." || value.includes("\u0000")
            || (targetPath ? !value.startsWith("/") : value.includes("/")))) {
            message = targetPath ? qsTr("Enter a full destination such as /Projects/report.txt.") : qsTr("Enter one name without slashes.");
            return;
        }
        const dest = current.path === "/" ? "/" + value : current.path + "/" + value;
        const data = {operation: op, path: subject?.path ?? "", revision: subject?.revision ?? "",
            folder: !!subject?.folder, id: subject?.id ?? "", parentId: current.id || ""};
        if (op === "download" || op === "open") {
            data.operation = "download";
            downloaded = (files.path === "/" ? "/" : files.path + "/") + value;
            data.local = downloaded;
            openDownload = op === "open";
        } else if (op === "upload" || op === "mkdir") {
            data.local = op === "upload" ? subject.path : "";
            data.localIdentity = op === "upload" ? subject.identity : "";
            data.path = dest;
            data.revision = "";
            data.id = "";
        } else if (op !== "delete") {
            data.target = targetPath ? value : dest;
            if (op === "rename")
                data.targetParentId = current.id || "";
        }
        message = "";
        client.request(drive, data);
    }
    OfflineDialog {
        id: offline
        client: panel.client
        drive: panel.drive
        files: panel.files
        onRevealLocal: (path, names) => {
            panel.close();
            panel.revealLocal(path, names);
        }
    }
    Connections {
        target: panel.client
        function onRevoked() {
            panel.clearSelection();
            panel.message = qsTr("Drive access changed. Refresh to continue.");
        }
        function onCompleted(operation, result) {
            if (!panel.visible || offline.visible || !result.ok)
                return;
            panel.action = "";
            if (operation === "authorized") {
                panel.entries = panel.client.drives;
                if (!panel.entries.length)
                    panel.message = qsTr("Enable Show in Files for a supported drive in Settings → Online Accounts.");
            } else if (operation === "list") {
                panel.stack = panel.pending;
                panel.loaded = true;
                panel.entries = result.items;
                list.currentIndex = -1;
                panel.message = panel.entries.length ? "" : qsTr("This folder is empty.");
            } else if (operation === "download") {
                panel.files.refresh();
                panel.message = qsTr("Saved to %1").arg(panel.downloaded);
                if (panel.openDownload) {
                    panel.close();
                    panel.opener.open(panel.downloaded);
                }
            } else {
                panel.load(panel.stack);
            }
        }
    }

    component Line: Label {
        Layout.fillWidth: true
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    contentItem: ColumnLayout {
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            visible: !panel.action
            ShellButton { text: qsTr("Up"); visible: !!panel.drive; enabled: !panel.locked; onClicked: panel.up() }
            Line {
                text: panel.drive ? panel.describe(panel.current, true) : qsTr("Choose a drive")
                maximumLineCount: 2
                elide: Text.ElideMiddle
            }
            ShellButton {
                objectName: "driveRefresh"
                text: qsTr("Refresh")
                enabled: !panel.locked
                onClicked: panel.drive ? panel.load(panel.stack) : panel.showDrives()
            }
        }
        Line {
            visible: !!text
            text: panel.client.error || (panel.locked ? qsTr("Working…") : panel.message)
            color: panel.client.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            maximumLineCount: 3
            elide: Text.ElideMiddle
        }
        ListView {
            id: list
            objectName: "driveItems"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !panel.action
            enabled: !panel.locked
            model: panel.entries
            clip: true
            ScrollBar.vertical: ShellScrollBar {}
            Keys.onReturnPressed: panel.visit(panel.selected)
            delegate: ShellItemDelegate {
                id: row
                required property int index
                required property var modelData
                width: list.width
                height: 48
                selectedOption: list.currentIndex === index
                objectName: "driveEntry-" + index
                Accessible.name: panel.describe(modelData, false)
                onClicked: {
                    list.currentIndex = index;
                    if (!panel.drive)
                        panel.visit(modelData);
                }
                onDoubleClicked: {
                    const entry = panel.entries[index];
                    if (panel.drive && entry?.path && entry.path === modelData.path && entry.id === modelData.id) {
                        list.currentIndex = index;
                        panel.visit(entry);
                    }
                }
                contentItem: RowLayout {
                    FileIcon {
                        name: !panel.drive ? "drive" : row.modelData.folder ? "folder" : "file"
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                    }
                    Line {
                        text: panel.describe(row.modelData, false)
                        maximumLineCount: 1
                        elide: Text.ElideMiddle
                    }
                    Label {
                        visible: panel.width > 435
                        text: row.modelData.provider ? panel.providerName(row.modelData.provider)
                            : row.modelData.folder ? qsTr("Folder")
                            : row.modelData.exportExtension ? qsTr("PDF export")
                            : row.modelData.downloadable === false ? qsTr("Online only")
                            : row.modelData.size >= 0 ? qsTr("%1 bytes").arg(Number(row.modelData.size).toLocaleString(Qt.locale(), "f", 0))
                            : qsTr("File")
                        color: ShellTheme.onSurfaceMuted
                        textFormat: Text.PlainText
                    }
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 5
            visible: !!panel.drive && panel.loaded && !panel.action
            enabled: !panel.locked
            ShellButton { objectName: "driveCreate"; text: qsTr("New folder"); onClicked: panel.prepare("mkdir") }
            ShellButton { text: qsTr("Upload selection"); enabled: !!panel.listing.selected && !panel.listing.selected.isFolder && !panel.listing.selected.isLink; onClicked: panel.prepare("upload") }
            ShellButton { objectName: "driveOpen"; text: qsTr("Open"); enabled: !!panel.selected && panel.selected.downloadable !== false; onClicked: panel.visit(panel.selected) }
            ShellButton { text: qsTr("Save a copy"); enabled: !!panel.selected && !panel.selected.folder && panel.selected.downloadable !== false; onClicked: panel.prepare("download") }
            ShellButton { text: qsTr("Rename"); enabled: !!panel.selected; onClicked: panel.prepare("rename") }
            ShellButton { text: qsTr("Move"); enabled: !!panel.selected; onClicked: panel.prepare("move") }
            ShellButton { text: qsTr("Copy"); enabled: !!panel.selected && !(panel.drive?.provider === "google" && panel.selected.folder); onClicked: panel.prepare("copy") }
            ShellButton {
                visible: panel.drive?.adapter === "webdav"
                text: qsTr("Keep offline…")
                enabled: !!panel.selected
                objectName: "chooseOffline"
                onClicked: offline.select(panel.selected)
            }
            ShellButton { text: panel.drive?.provider === "google" ? qsTr("Move to Trash…") : qsTr("Delete…"); enabled: !!panel.selected && !(panel.drive?.provider === "dropbox" && panel.selected.folder); onClicked: panel.prepare("delete") }
        }
        ColumnLayout {
            visible: !!panel.action
            Layout.fillWidth: true
            Layout.fillHeight: true
            Line {
                text: panel.action === "delete" && panel.drive?.provider === "google" ? qsTr("Move %1 to Google Drive Trash?").arg(panel.describe(panel.subject, true))
                    : panel.action === "delete" ? qsTr("Delete %1 on %2? This may permanently remove the original and all contents.").arg(panel.subject?.path ?? "").arg(panel.label)
                    : panel.action === "download" || panel.action === "open" ? qsTr("Save a separate copy in %1. Edits stay local.").arg(panel.files.path)
                    : panel.action === "upload" ? qsTr("Upload %1 to %2").arg(panel.subject?.path ?? "").arg(panel.current.path)
                    : panel.action === "copy" || panel.action === "move" ? qsTr("Enter the destination path on this drive, including the name.")
                    : qsTr("Name in %1").arg(panel.current.path)
            }
            ShellTextField {
                id: field
                objectName: "driveName"
                Layout.fillWidth: true
                visible: panel.action !== "delete"
                enabled: !panel.locked
                maximumLength: 4096
                Accessible.name: qsTr("Destination")
            }
            Item { Layout.fillHeight: true }
        }
        RowLayout {
            Layout.fillWidth: true
            ShellButton {
                text: panel.locked ? qsTr("Cancel operation") : panel.action ? qsTr("Back") : qsTr("Close")
                objectName: "driveClose"
                onClicked: {
                    if (panel.locked) panel.client.cancel();
                    else if (panel.action) panel.action = "";
                    else panel.close();
                }
            }
            ShellButton {
                objectName: "driveOffline"
                visible: !panel.action && (!panel.drive || panel.drive.adapter === "webdav")
                enabled: !panel.locked
                text: panel.drive ? qsTr("Offline copies") : qsTr("Local recovery")
                onClicked: offline.showPins()
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                objectName: "driveApply"
                visible: !!panel.action
                enabled: !panel.locked
                text: panel.action === "delete" ? (panel.drive?.provider === "google" ? qsTr("Move to Trash") : qsTr("Delete on drive")) : panel.action === "open" ? qsTr("Save and open") : qsTr("Confirm")
                onClicked: panel.submitOperation()
            }
        }
    }
}
