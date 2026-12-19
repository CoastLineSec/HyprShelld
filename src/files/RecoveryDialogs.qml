pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root
    required property var files
    required property FileBrowser listing
    required property var recovery
    required property var details
    required property var transfers
    readonly property bool active: bin.visible || confirm.visible || info.visible
    readonly property bool editing: info.visible && info.dirty
    readonly property bool canUndo: recovery.canUndo || (details.canUndo && !transfers.busy)
    signal feedback(string text)

    function clearError() {
        recovery.clearError();
        details.clearError();
    }
    function undo() {
        clearError();
        if (details.canUndo)
            details.undo(recovery, transfers);
        else
            recovery.undo();
    }
    function trash() {
        clearError();
        const items = files.sources(listing.rows);
        if (items.length)
            recovery.trash(items);
    }
    function erase() {
        clearError();
        const items = files.sources(listing.rows);
        if (items.length)
            confirm.ask("erase", items);
    }
    function showTrash() {
        clearError();
        recovery.refresh();
        bin.open();
    }
    function properties() {
        clearError();
        const source = listing.row < 0 ? files.destination(-1) : files.sources(listing.rows)[0];
        if (!source?.path)
            return;
        const data = details.inspect(source);
        info.dataSet = data;
        info.mode = data.mode || 0;
        info.gid = data.gid ?? -1;
        ownerId.text = String(data.uid ?? "");
        info.problem = data.error || "";
        info.open();
    }
    function cancelEdit() { info.reject(); }
    function timestamp(text) {
        const date = new Date(text);
        return isNaN(date.getTime()) ? "—" : ShellTime.formatDateTime(date, ShellTime.showSeconds);
    }

    Connections {
        target: root.recovery
        function onMutationFinished() {
            root.files.refresh();
        }
    }

    component Line: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
    }

    ShellAppDialog {
        id: bin
        objectName: "trashDialog"
        title: qsTr("Trash")
        anchors.centerIn: parent
        width: Math.min(628, root.width - 24)
        height: Math.min(530, root.height - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        onOpened: entries.forceActiveFocus()
        onClosed: root.listing.focusView()
        readonly property var selection: root.recovery.items[entries.currentIndex]
        contentItem: ColumnLayout {
            spacing: 10
            Line {
                objectName: "trashError"
                visible: !!text
                text: root.recovery.error
                maximumLineCount: 3
                elide: Text.ElideRight
                color: ShellTheme.error
                Accessible.role: Accessible.AlertMessage
            }
            ListView {
                id: entries
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: root.recovery.items
                enabled: !root.recovery.busy
                Accessible.name: qsTr("Items in Trash")
                ScrollBar.vertical: ShellScrollBar {}
                Label {
                    anchors.centerIn: parent
                    text: root.recovery.busy ? qsTr("Working…") : qsTr("Trash is empty")
                    visible: !entries.count && !root.recovery.error
                    color: ShellTheme.onSurfaceMuted
                }
                delegate: ShellItemDelegate {
                    id: row
                    required property int index
                    required property var modelData
                    objectName: "trashItem-" + index
                    width: entries.width - 12
                    height: ControlMetrics.precise ? 62 : 72
                    selectedOption: ListView.isCurrentItem
                    Accessible.name: modelData.path
                    onClicked: {
                        entries.currentIndex = index;
                        entries.forceActiveFocus();
                    }
                    contentItem: RowLayout {
                        spacing: 10
                        FileIcon { name: row.modelData.folder ? "folder" : "file" }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Line {
                                text: row.modelData.name
                                font.weight: Font.DemiBold
                                wrapMode: Text.NoWrap
                                elide: Text.ElideMiddle
                            }
                            Line {
                                text: row.modelData.path
                                wrapMode: Text.NoWrap
                                elide: Text.ElideMiddle
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                            }
                            Line {
                                visible: bin.width < 510
                                text: root.timestamp(row.modelData.deleted)
                                font.pixelSize: 12
                                color: ShellTheme.onSurfaceMuted
                            }
                        }
                        Label {
                            visible: bin.width >= 510
                            text: root.timestamp(row.modelData.deleted)
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 12
                        }
                    }
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: bin.width < 500 ? 2 : 4
                ShellButton {
                    objectName: "emptyTrash"
                    Layout.fillWidth: true
                    text: qsTr("Empty Trash…")
                    enabled: !root.recovery.busy && entries.count > 0
                    onClicked: confirm.ask("empty", root.recovery.items)
                }
                ShellButton {
                    objectName: "purgeTrash"
                    Layout.fillWidth: true
                    text: qsTr("Delete…")
                    enabled: !root.recovery.busy && !!bin.selection
                    onClicked: confirm.ask("purge", [bin.selection])
                }
                ShellButton {
                    objectName: "closeTrash"
                    Layout.fillWidth: true
                    text: qsTr("Close")
                    onClicked: bin.reject()
                }
                ShellButton {
                    objectName: "restoreTrash"
                    Layout.fillWidth: true
                    text: qsTr("Restore")
                    highlighted: true
                    enabled: !root.recovery.busy && !!bin.selection
                    onClicked: root.recovery.restore(bin.selection.id)
                }
            }
        }
    }

    ShellAppDialog {
        id: confirm
        objectName: "confirmEraseDialog"
        property string operation
        property var targets: []
        readonly property bool changedInTrash: {
            if (!visible || operation !== "empty" || root.recovery.busy)
                return false;
            const entries = root.recovery.items;
            return entries.length !== targets.length || targets.some((item, i) => item.id !== entries[i].id);
        }
        title: operation === "empty" ? qsTr("Empty Trash?") : qsTr("Delete permanently?")
        anchors.centerIn: parent
        width: Math.min(498, root.width - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        onOpened: cancelErase.forceActiveFocus()
        onClosed: {
            targets = [];
            if (bin.visible)
                entries.forceActiveFocus();
            else
                root.listing.focusView();
        }

        function ask(action, items) {
            operation = action;
            // A second window may refresh the shared Trash model during review.
            targets = action === "empty" ? Array.from(items, item => ({id: item.id, path: item.path})) : items;
            open();
        }
        function remove() {
            if (!targets.length || root.recovery.busy || changedInTrash)
                return;
            if (operation === "empty")
                root.recovery.empty(true);
            else if (operation === "purge")
                root.recovery.purge(targets[0].id, true);
            else
                root.recovery.erase(targets, true);
            accept();
        }

        contentItem: ColumnLayout {
            spacing: 12
            Line {
                text: confirm.changedInTrash ? qsTr("Trash changed in another window. Cancel and review the updated list.")
                    : confirm.targets.length === 1 ? qsTr("This item and its contents will be lost. This cannot be undone.")
                    : qsTr("These %1 items and their contents will be lost. This cannot be undone.").arg(confirm.targets.length)
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(28 * count, Math.max(42, Math.min(root.height - 250, 174)))
                model: confirm.targets
                clip: true
                ScrollBar.vertical: ShellScrollBar {}
                delegate: Label {
                    required property var modelData
                    text: modelData.path
                    textFormat: Text.PlainText
                    width: ListView.view.width - 12
                    height: 28
                    elide: Text.ElideMiddle
                    verticalAlignment: Text.AlignVCenter
                    color: ShellTheme.onSurfaceMuted
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton {
                    id: cancelErase
                    objectName: "cancelErase"
                    text: qsTr("Cancel")
                    onClicked: confirm.reject()
                }
                ShellButton {
                    objectName: "confirmErase"
                    text: confirm.operation === "empty" ? qsTr("Empty Trash") : qsTr("Delete")
                    palette.buttonText: ShellTheme.error
                    enabled: !root.recovery.busy && !confirm.changedInTrash && confirm.targets.length > 0
                    onClicked: confirm.remove()
                }
            }
        }
    }

    ShellAppDialog {
        id: info
        objectName: "propertiesDialog"
        title: qsTr("Properties")
        anchors.centerIn: parent
        width: Math.min(528, root.width - 24)
        height: Math.min(578, root.height - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        onClosed: root.listing.focusView()
        property var dataSet: ({})
        property int mode: 0
        property double gid: -1
        property string problem
        readonly property double uid: dataSet.ownerEditable ? Number(ownerId.text) : dataSet.uid ?? -1
        readonly property bool validOwner: !dataSet.ownerEditable || (ownerId.acceptableInput && Number(ownerId.text) < 4294967295)
        readonly property bool dirty: !!dataSet.editable
            && (!validOwner || mode !== dataSet.mode || gid !== dataSet.gid || uid !== dataSet.uid)
        readonly property var classes: [qsTr("Owner"), qsTr("Group"), qsTr("Others")]
        readonly property var rights: [qsTr("Read"), qsTr("Write"), qsTr("Execute")]

        function apply() {
            if (!dirty || !validOwner)
                return;
            problem = root.details.apply(dataSet, mode, uid, gid);
            if (problem)
                return;
            root.files.refresh();
            root.feedback(qsTr("Permissions updated"));
            accept();
        }

        contentItem: ColumnLayout {
            spacing: 10
            ShellScrollView {
                id: scroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth
                stableGutter: true
                revealFocus: true
                onVisibleChanged: if (visible && contentItem instanceof Flickable) (contentItem as Flickable).contentY = 0
                ColumnLayout {
                    width: scroll.availableWidth
                    spacing: 10
                    visible: !info.dataSet.error
                    Line {
                        text: info.dataSet.name || ""
                        font.pixelSize: 17
                        font.weight: Font.DemiBold
                        wrapMode: Text.WrapAnywhere
                    }
                    Line {
                        text: info.dataSet.path || ""
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.WrapAnywhere
                        font.pixelSize: 13
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        rowSpacing: 9
                        columnSpacing: 12
                        Label { text: qsTr("Type"); color: ShellTheme.onSurfaceMuted }
                        Line { text: info.dataSet.type || "—" }
                        Label { text: qsTr("Size"); color: ShellTheme.onSurfaceMuted }
                        Line { text: info.dataSet.size || "—" }
                        Label { text: qsTr("Modified"); color: ShellTheme.onSurfaceMuted }
                        Line { text: root.timestamp(info.dataSet.modified) }
                        Label { visible: !!info.dataSet.linkTarget; text: qsTr("Points to"); color: ShellTheme.onSurfaceMuted }
                        Line { visible: !!info.dataSet.linkTarget; text: info.dataSet.linkTarget || ""; wrapMode: Text.WrapAnywhere }
                    }

                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: ShellTheme.outline }
                    Line {
                        font.weight: Font.DemiBold
                        text: qsTr("Permissions")
                        Accessible.role: Accessible.Heading
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 12
                        Label { text: qsTr("Owner"); color: ShellTheme.onSurfaceMuted }
                        RowLayout {
                            Layout.fillWidth: true
                            Line {
                                text: info.dataSet.owner || "—"
                                wrapMode: Text.WrapAnywhere
                            }
                            ShellTextField {
                                id: ownerId
                                objectName: "ownerId"
                                visible: !!info.dataSet.ownerEditable
                                Accessible.name: qsTr("Owner user ID")
                                Layout.preferredWidth: 110
                                validator: RegularExpressionValidator { regularExpression: /0|[1-9][0-9]{0,9}/ }
                            }
                        }
                        Label { text: qsTr("Group"); color: ShellTheme.onSurfaceMuted }
                        Line {
                            visible: !groups.visible
                            text: info.dataSet.group || "—"
                            wrapMode: Text.WrapAnywhere
                        }
                        ShellComboBox {
                            id: groups
                            objectName: "groupChoice"
                            visible: !!info.dataSet.editable && count > 1
                            Layout.fillWidth: true
                            textRole: "name"
                            valueRole: "gid"
                            model: info.dataSet.groups || []
                            currentIndex: model.findIndex(group => group.gid === info.gid)
                            Accessible.name: qsTr("Group")
                            onActivated: index => info.gid = model[index].gid
                        }
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 4
                        columnSpacing: 2
                        rowSpacing: 2
                        Item { Layout.fillWidth: true }
                        Repeater {
                            model: info.rights
                            delegate: Label {
                                required property string modelData
                                Layout.alignment: Qt.AlignHCenter
                                text: modelData
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                            }
                        }
                        Repeater {
                            model: info.classes
                            delegate: Label {
                                required property int index
                                required property string modelData
                                Layout.row: index + 1
                                Layout.column: 0
                                text: modelData
                                color: ShellTheme.onSurface
                            }
                        }
                        Repeater {
                            model: 9
                            delegate: ShellCheckBox {
                                required property int index
                                readonly property int mask: 1 << (8 - index)
                                Layout.row: Math.floor(index / 3) + 1
                                Layout.column: index % 3 + 1
                                Layout.alignment: Qt.AlignHCenter
                                objectName: "mode-" + index
                                Accessible.name: qsTr("%1 %2").arg(info.classes[Math.floor(index / 3)]).arg(info.rights[index % 3])
                                enabled: !!info.dataSet.editable
                                checked: (info.mode & mask) !== 0
                                onToggled: info.mode = checked ? info.mode | mask : info.mode & ~mask
                            }
                        }
                    }
                    Line {
                        visible: !info.dataSet.editable
                        text: qsTr("Permissions are read-only for this item.")
                        color: ShellTheme.onSurfaceMuted
                    }
                }
            }
            Line {
                objectName: "permissionError"
                visible: !!text
                text: info.validOwner ? info.problem : qsTr("Enter a valid numeric user ID.")
                color: ShellTheme.error
                Accessible.role: Accessible.AlertMessage
                maximumLineCount: 3
                elide: Text.ElideRight
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ShellButton {
                    objectName: "closeProperties"
                    text: info.dirty ? qsTr("Cancel") : qsTr("Close")
                    onClicked: info.reject()
                }
                ShellButton {
                    objectName: "saveProperties"
                    visible: !!info.dataSet.editable
                    text: qsTr("Apply")
                    highlighted: true
                    enabled: info.dirty && info.validOwner
                    onClicked: info.apply()
                }
            }
        }
    }
}
