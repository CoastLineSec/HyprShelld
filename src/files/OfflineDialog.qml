pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: panel
    required property var client
    required property var drive
    required property var files
    signal revealLocal(string path, var names)
    property var subject: null
    property var copies: []
    property var estimate: null
    property string confirmation
    property var conflicts: null
    property var decision: null
    readonly property bool reviewing: conflicts !== null
    readonly property var conflict: decision ?? conflicts?.[conflictList.currentIndex] ?? null
    readonly property bool canResolve: conflict?.kind === "edited" && !!conflict.token
    readonly property var selected: copies[chooser.currentIndex] ?? null
    readonly property bool connected: !!drive
    readonly property bool locked: client.busy
    readonly property bool frozen: selected?.status === "stopped"
    readonly property bool paused: selected?.status === "paused"

    objectName: "offlineDialog"
    title: reviewing ? qsTr("Review conflicts") : subject ? qsTr("Keep offline")
        : connected ? qsTr("Offline copies") : qsTr("Local recovery")
    anchors.centerIn: parent
    width: Math.min(578, parent.width - 24)
    height: Math.min(550, parent.height - 24)
    modal: true
    focus: true
    closePolicy: locked ? Popup.NoAutoClose : Popup.CloseOnEscape

    function showPins() {
        if (locked)
            return;
        clearSelection();
        open();
        client.request(drive || {}, {operation: connected ? "offline" : "recoveries"});
    }
    function select(row) {
        if (!row || locked || !drive)
            return;
        clearSelection();
        subject = row;
        limit.value = 1024;
        custom.checked = false;
        destination.text = files.path;
        open();
        client.request(drive, {operation: "estimate", path: row.path, folder: row.folder});
    }
    function clearSelection() {
        conflicts = null;
        decision = null;
        confirmation = "";
        estimate = null;
        subject = null;
        copies = [];
    }
    function choose(choice) {
        if (locked || !canResolve || confirmation)
            return;
        decision = conflict;
        confirmation = choice;
    }
    function request(op) {
        if (!selected || !connected || locked)
            return;
        const data = {operation: op, path: selected.path};
        if (op === "resolve") {
            if (!decision || !canResolve || !["local", "server", "both"].includes(confirmation))
                return;
            data.entry = decision.path;
            data.token = decision.token;
            data.choice = confirmation;
        }
        // Cancellation has no completion signal. Never reuse a submitted decision.
        conflicts = null;
        decision = null;
        confirmation = "";
        client.request(drive, data);
    }
    function version(size, modified) {
        if (typeof size !== "number" || size < 0)
            return qsTr("Size unavailable");
        const date = new Date(modified || "");
        const bytes = Qt.locale().formattedDataSize(size);
        return isNaN(date.getTime()) ? bytes : bytes + "  ·  " + ShellTime.formatDateTime(date, false);
    }
    function resolutionLabel(choice) {
        return choice === "local" ? qsTr("Use local") : choice === "server" ? qsTr("Use server") : qsTr("Keep both");
    }
    function showLocal(path, folder) {
        const slash = path.lastIndexOf("/");
        if (slash < 0)
            return;
        close();
        revealLocal(folder ? path : path.slice(0, slash) || "/", folder ? [] : [path.slice(slash + 1)]);
    }
    function state(item) {
        if (!connected)
            return qsTr("Local copy");
        switch (item?.status) {
        case "offline": return qsTr("Kept offline");
        case "pending": return qsTr("Pending sync");
        case "paused": return qsTr("Paused");
        case "stopped": return qsTr("Sync stopped");
        case "conflict": return qsTr("Conflict");
        default: return qsTr("Needs attention");
        }
    }

    Connections {
        target: panel.client
        function onRevoked() {
            panel.close();
            panel.clearSelection();
        }
        function onCompleted(op, result) {
            if (!panel.visible)
                return;
            if (op === "estimate") {
                panel.estimate = result.ok ? result : null;
                return;
            }
            const path = panel.subject?.path || panel.selected?.path;
            if (result.items) {
                panel.copies = result.items;
                const index = panel.copies.findIndex(item => item.path === path);
                chooser.currentIndex = index < 0 && panel.copies.length ? 0 : index;
                if (op === "pin" && (result.ok || index >= 0))
                    panel.subject = null;
            }
            if (!result.ok)
                return;
            if (["pin", "sync", "resolve", "resume", "free"].includes(op))
                panel.files.refresh();
            if (panel.selected?.path !== path || panel.selected?.status !== "conflict")
                return;
            if (op === "review") {
                panel.conflicts = result.conflicts ?? [];
                conflictList.currentIndex = panel.conflicts.length ? 0 : -1;
                conflictList.forceActiveFocus(Qt.TabFocusReason);
            } else if (op === "resolve") {
                panel.request("review");
            }
        }
    }

    component Line: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
    }

    contentItem: ColumnLayout {
        spacing: 9
        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            stableGutter: true
            revealFocus: true
            clip: true
            onVisibleChanged: if (visible && contentItem instanceof Flickable) (contentItem as Flickable).contentY = 0
            ColumnLayout {
                width: scroll.availableWidth
                spacing: 10
                enabled: !panel.locked
                Line {
                    font.weight: Font.DemiBold
                    text: panel.drive?.name || qsTr("Copies saved on this computer")
                }
                ColumnLayout {
                    visible: !!panel.subject
                    Layout.fillWidth: true
                    spacing: 10
                    Line {
                        text: panel.subject?.path ?? ""
                        color: ShellTheme.accentText
                    }
                    Line {
                        visible: !!panel.estimate
                        text: qsTr("%1 items · %2 to download").arg(panel.estimate?.count ?? 0)
                            .arg(Qt.locale().formattedDataSize(panel.estimate?.bytes ?? 0))
                    }
                    Line {
                        text: qsTr("Sync sends local edits and new files to this drive and downloads changes here. Deletions stop sync for review. Hidden items and links are unsupported.")
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Line { text: qsTr("Limit for this copy (MiB)") }
                        ShellSpinBox {
                            id: limit
                            objectName: "offlineLimit"
                            from: 1
                            to: 16384
                            editable: true
                            Accessible.name: qsTr("Storage limit in MiB")
                        }
                    }
                    Line {
                        visible: !!panel.estimate && panel.estimate.bytes > limit.value * 1048576
                        color: ShellTheme.warning
                        text: qsTr("Increase the limit or select a smaller item.")
                    }
                    ShellCheckBox {
                        id: custom
                        objectName: "offlineCustom"
                        text: qsTr("Use a folder I choose")
                    }
                    ShellTextField {
                        id: destination
                        objectName: "offlineLocal"
                        visible: custom.checked
                        Layout.fillWidth: true
                        Accessible.name: qsTr("Local parent folder")
                    }
                    Line {
                        color: ShellTheme.onSurfaceMuted
                        text: custom.checked
                            ? qsTr("Files creates a new item in this folder. You manage the local copy.")
                            : qsTr("Files manages this copy in private storage. You can open it locally or free up space later.")
                    }
                }
                ColumnLayout {
                    visible: !panel.subject && !panel.reviewing
                    Layout.fillWidth: true
                    spacing: 10
                    Line {
                        visible: !panel.selected && !panel.locked && !panel.client.error
                        text: qsTr("No offline copies")
                        color: ShellTheme.onSurfaceMuted
                    }
                    ShellComboBox {
                        id: chooser
                        objectName: "offlineCopies"
                        Layout.fillWidth: true
                        visible: count > 0
                        textRole: "label"
                        model: panel.copies.map(item => ({ label: panel.connected ? item.path : (item.name || "") + "  ·  " + item.path }))
                        Accessible.name: qsTr("Offline copy")
                        onActivated: panel.confirmation = ""
                    }
                    ColumnLayout {
                        visible: !!panel.selected
                        Layout.fillWidth: true
                        spacing: 10
                        Line {
                            text: panel.state(panel.selected) + "  ·  " + Qt.locale().formattedDataSize(panel.selected?.bytes ?? 0)
                            font.weight: Font.DemiBold
                            color: panel.selected?.error ? ShellTheme.warning : ShellTheme.accentText
                        }
                        Line {
                            text: panel.selected?.local ?? ""
                            wrapMode: Text.WrapAnywhere
                            color: ShellTheme.onSurfaceMuted
                        }
                        Line {
                            visible: !!text && !panel.client.error
                            text: panel.selected?.error ?? ""
                            color: ShellTheme.warning
                        }
                        Line {
                            visible: panel.connected && !panel.frozen
                            text: qsTr("Sync exchanges changes in both directions. Deletions require review.")
                        }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: panel.width > 510 ? 3 : panel.width > 355 ? 2 : 1
                            visible: !panel.confirmation
                            ShellButton {
                                objectName: "offlineReveal"
                                Layout.fillWidth: true
                                text: qsTr("Show locally")
                                onClicked: panel.showLocal(panel.selected.local, panel.selected.folder)
                            }
                            ShellButton {
                                objectName: "offlineEarlier"
                                visible: !!panel.selected?.savedFolder
                                Layout.fillWidth: true
                                text: qsTr("Earlier copies")
                                onClicked: panel.showLocal(panel.selected.savedFolder, true)
                            }
                            ShellButton {
                                objectName: "offlineSync"
                                Layout.fillWidth: true
                                visible: panel.connected && !panel.paused && !panel.frozen
                                text: qsTr("Sync now")
                                onClicked: panel.request("sync")
                            }
                            ShellButton {
                                objectName: "offlinePause"
                                Layout.fillWidth: true
                                visible: panel.connected && !panel.frozen
                                text: panel.paused ? qsTr("Resume") : qsTr("Pause")
                                onClicked: panel.request(panel.paused ? "resume" : "pause")
                            }
                            ShellButton {
                                objectName: "offlineReview"
                                Layout.fillWidth: true
                                visible: panel.connected && panel.selected?.status === "conflict"
                                text: qsTr("Review conflicts…")
                                onClicked: panel.request("review")
                            }
                            ShellButton {
                                objectName: "offlineStop"
                                Layout.fillWidth: true
                                visible: panel.connected && !panel.frozen
                                text: qsTr("Stop syncing…")
                                onClicked: panel.confirmation = "stop"
                            }
                            ShellButton {
                                objectName: "offlineForget"
                                Layout.fillWidth: true
                                visible: panel.connected && panel.frozen
                                text: qsTr("Forget selection…")
                                onClicked: panel.confirmation = "forget"
                            }
                            ShellButton {
                                objectName: "offlineFree"
                                Layout.fillWidth: true
                                visible: panel.connected && !!panel.selected?.managed
                                text: qsTr("Free up space…")
                                onClicked: panel.confirmation = "free"
                            }
                        }
                        Line {
                            visible: !!panel.confirmation
                            text: panel.confirmation === "free" ? qsTr("Remove the local copy if it has no changes? Check the drive first. Files will only delete local data.")
                                : panel.confirmation === "stop" ? qsTr("Stop syncing permanently? Your local and drive copies will remain.")
                                : qsTr("Remove this stopped selection from Offline copies? All files will remain. Choose an unused location to sync it again.")
                        }
                    }
                }
                ColumnLayout {
                    visible: panel.reviewing
                    Layout.fillWidth: true
                    spacing: 10
                    Line {
                        text: panel.conflicts?.length
                            ? qsTr("Select a file to compare versions (%1 remaining).").arg(panel.conflicts.length)
                            : qsTr("No conflicts to review. Go back and choose Sync now to check for changes.")
                        color: ShellTheme.onSurfaceMuted
                        visible: !panel.confirmation
                    }
                    ListView {
                        id: conflictList
                        objectName: "offlineConflictList"
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(3, count) * 40
                        visible: !panel.confirmation && count > 0
                        enabled: visible
                        activeFocusOnTab: true
                        clip: true
                        model: panel.conflicts ?? []
                        ScrollBar.vertical: ShellScrollBar {}
                        Accessible.name: qsTr("Conflicting files")
                        delegate: ShellItemDelegate {
                            id: row
                            required property int index
                            required property var modelData
                            objectName: "offlineConflict-" + index
                            width: conflictList.width
                            height: 40
                            selectedOption: index === conflictList.currentIndex
                            Accessible.name: modelData.path
                            onClicked: conflictList.currentIndex = index
                            contentItem: Line {
                                text: row.modelData.path
                                elide: Text.ElideMiddle
                                maximumLineCount: 1
                            }
                        }
                    }
                    Line {
                        objectName: "offlineConflictPath"
                        visible: !!panel.conflict
                        text: panel.conflict?.path ?? ""
                        wrapMode: Text.WrapAnywhere
                        font.weight: Font.DemiBold
                    }
                    GridLayout {
                        visible: !!panel.conflict
                        Layout.fillWidth: true
                        columns: panel.width > 425 ? 2 : 1
                        columnSpacing: 14
                        rowSpacing: 4
                        Repeater {
                            model: ["local", "server"]
                            delegate: ColumnLayout {
                                id: side
                                required property string modelData
                                readonly property bool local: modelData === "local"
                                readonly property bool missing: panel.conflict?.kind === "missingBoth"
                                    || panel.conflict?.kind === (local ? "missingLocal" : "missingServer")
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                spacing: 2
                                Line {
                                    text: side.local ? qsTr("Local") : qsTr("Server")
                                    color: ShellTheme.onSurfaceMuted
                                }
                                Line {
                                    objectName: side.local ? "offlineLocalVersion" : "offlineServerVersion"
                                    text: !panel.conflict ? "" : side.missing ? qsTr("Missing")
                                        : panel.conflict.folder ? qsTr("Folder")
                                        : side.local ? panel.version(panel.conflict.localSize, panel.conflict.localModified)
                                        : panel.version(panel.conflict.serverSize, panel.conflict.serverModified)
                                    color: side.missing ? ShellTheme.warning : ShellTheme.onSurface
                                }
                            }
                        }
                    }
                    Line {
                        objectName: "offlineMissing"
                        visible: !!panel.conflict && !panel.canResolve
                        color: ShellTheme.warning
                        text: qsTr("Restore missing items to their original locations, then sync again. You can also stop syncing this selection. Files won’t delete either copy.")
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: panel.width > 410 ? 3 : 1
                        visible: panel.canResolve && !panel.confirmation
                        Repeater {
                            model: ["both", "local", "server"]
                            delegate: ShellButton {
                                required property string modelData
                                Layout.fillWidth: true
                                objectName: "offlineChoose-" + modelData
                                text: qsTr("%1…").arg(panel.resolutionLabel(modelData))
                                onClicked: panel.choose(modelData)
                            }
                        }
                    }
                    Line {
                        objectName: "offlineResolution"
                        visible: !!panel.confirmation
                        text: panel.confirmation === "local"
                            ? qsTr("Save the server version in Earlier copies and replace it on the drive with your local file?")
                            : panel.confirmation === "server"
                            ? qsTr("Save your local file in Earlier copies and replace it with the server version?")
                            : qsTr("Save both versions in Earlier copies and use the server version for the synced file?")
                    }
                }
                ShellCheckBox {
                    objectName: "offlineSchedule"
                    visible: panel.connected && !panel.subject && !panel.confirmation && !panel.reviewing
                    text: qsTr("Sync offline copies automatically")
                    checked: panel.client.scheduling
                    onToggled: panel.client.scheduling = checked
                }
            }
        }
        Line {
            visible: !!text
            text: panel.locked ? qsTr("Working…") : panel.client.error
            maximumLineCount: 3
            elide: Text.ElideRight
            color: panel.client.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            Accessible.role: Accessible.AlertMessage
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            ShellButton {
                objectName: "offlineClose"
                text: panel.locked || panel.confirmation ? qsTr("Cancel") : panel.reviewing ? qsTr("Back") : qsTr("Close")
                onClicked: {
                    if (panel.locked)
                        panel.client.cancel();
                    else if (panel.confirmation) {
                        panel.decision = null;
                        panel.confirmation = "";
                    } else if (panel.reviewing)
                        panel.conflicts = null;
                    else
                        panel.close();
                }
            }
            ShellButton {
                objectName: "offlineConfirm"
                visible: !!panel.confirmation
                enabled: !panel.locked
                text: panel.reviewing ? panel.resolutionLabel(panel.confirmation)
                    : panel.confirmation === "stop" ? qsTr("Stop syncing")
                    : panel.confirmation === "free" ? qsTr("Free up space") : qsTr("Forget selection")
                onClicked: panel.request(panel.reviewing ? "resolve" : panel.confirmation)
            }
            ShellButton {
                objectName: "offlinePin"
                text: qsTr("Keep offline")
                highlighted: true
                visible: !!panel.subject
                enabled: !panel.locked && !!panel.estimate && panel.estimate.bytes <= limit.value * 1048576
                    && (!custom.checked || destination.text.startsWith("/"))
                onClicked: panel.client.request(panel.drive, {
                    operation: "pin", path: panel.subject.path, folder: panel.subject.folder,
                    limitMiB: limit.value, local: custom.checked ? destination.text : ""
                })
            }
        }
    }
}
