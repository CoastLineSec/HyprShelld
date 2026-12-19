pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root

    required property var store
    required property bool locked
    required property bool compact
    readonly property bool importing: !!store && store.importing
    readonly property bool busy: importing || picker.visible || viewer.visible || exporter.busy
    readonly property string status: exporter.status || store?.error || ""
    readonly property bool failed: exporter.status ? exporter.failed : !!store?.error
    readonly property var files: store ? Array.from(store.items) : []
    readonly property int count: files.length
    readonly property int columns: width >= 820 ? 3 : width >= 630 ? 2 : 1
    readonly property bool paged: count > columns
    readonly property string limits: store ? qsTr("%1 files · %2 MiB each · %3 MiB total")
        .arg(store.fileLimit).arg(store.byteLimit / 1048576).arg(store.totalLimit / 1048576) : ""
    property int offset: 0
    readonly property int first: Math.min(offset, Math.max(0, count - columns))
    property int previousCount: 0
    property int current: 0
    signal edited()

    implicitHeight: row.implicitHeight
    Component.onCompleted: previousCount = count

    function chooseFiles() {
        if (attach.enabled) {
            attach.forceActiveFocus(Qt.TabFocusReason);
            picker.open();
        }
    }

    function addFiles(urls) {
        if (store && !locked && !importing)
            store.addFiles(urls);
    }
    function cancel() {
        exporter.cancel();
        if (picker.visible)
            picker.close();
        if (viewer.visible)
            viewer.close();
        if (importing)
            store.cancelImport();
    }

    function focusFile(index) {
        if (!count) {
            attach.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        current = Math.max(0, Math.min(index, count - 1));
        if (current < first || current >= first + columns)
            offset = current;
        Qt.callLater(() => {
            if (!locked && !busy)
                (entries.itemAt(current - first) as AttachmentEntry)?.focusPreview();
        });
    }

    function removeFile(index) {
        if (!locked && !busy && files[index]) {
            store.remove(files[index].id);
            focusFile(index);
        }
    }

    Shortcut {
        sequence: "Ctrl+Shift+S"
        enabled: saveAllButton.visible && saveAllButton.enabled
        onActivated: exporter.saveAll()
    }

    Connections {
        target: root.store
        function onEdited() {
            root.offset = root.count > root.previousCount ? Math.max(0, root.count - root.columns) : root.first;
            root.previousCount = root.count;
            root.edited();
        }
    }

    Dialogs.FileDialog {
        id: picker
        objectName: "emailAttachmentPicker"
        title: qsTr("Attach local files")
        fileMode: Dialogs.FileDialog.OpenFiles
        options: Dialogs.FileDialog.DontResolveSymlinks
        onAccepted: root.addFiles(selectedFiles)
    }

    RowLayout {
        id: row
        anchors.fill: parent
        spacing: root.compact ? 4 : 8

        EmailButton {
            id: attach
            objectName: "emailAttachFiles"
            text: qsTr("Attach files")
            enabled: !!root.store && !root.locked && !root.busy && root.count < root.store.fileLimit
            implicitHeight: root.compact ? 38 : 44
            implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
            Accessible.description: root.limits
            onClicked: root.chooseFiles()
            contentItem: RowLayout {
                spacing: 7
                EmailIcon {
                    visible: !root.compact || !root.count
                    name: "attachment"
                    color: attach.enabled ? ShellTheme.accentText : ShellTheme.onSurfaceDisabled
                }
                Label {
                    text: attach.text
                    font: attach.font
                    color: attach.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                }
            }
        }
        EmailButton {
            id: saveAllButton
            objectName: "emailAttachmentSaveAll"
            visible: root.count > 0
            enabled: !root.locked && !root.busy
            text: qsTr("Save all…")
            implicitHeight: root.compact ? 38 : 44
            implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
            Accessible.description: qsTr("Save all attachments to a folder · Ctrl+Shift+S")
            onClicked: exporter.saveAll()
        }
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.count === 0
            text: root.importing ? qsTr("Copying files…")
                : root.compact ? root.limits : qsTr("Drop files here · %1").arg(root.limits)
            horizontalAlignment: Text.AlignRight
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
        }

        component PageButton: EmailButton {
            visible: root.paged
            implicitWidth: 32
            implicitHeight: 36
            horizontalPadding: 0
            font.pixelSize: 22
        }
        PageButton {
            objectName: "emailPreviousAttachment"
            text: mirrored ? "›" : "‹"
            Accessible.name: qsTr("Previous attachment")
            enabled: root.first > 0
            onClicked: root.focusFile(root.first - root.columns)
        }
        Repeater {
            id: entries
            model: root.files.slice(root.first, root.first + root.columns)
            delegate: AttachmentEntry {}
        }
        PageButton {
            objectName: "emailNextAttachment"
            text: mirrored ? "‹" : "›"
            Accessible.name: qsTr("Next attachment")
            enabled: root.first + root.columns < root.count
            onClicked: root.focusFile(root.first + root.columns)
        }
    }

    component AttachmentEntry: Rectangle {
        id: entry
        required property var modelData
        required property int index
        readonly property int position: root.first + index
        function focusPreview() { preview.forceActiveFocus(Qt.TabFocusReason); }
        Keys.onPressed: event => {
            if (root.locked || root.busy)
                return;
            switch (event.key) {
            case Qt.Key_Left: root.focusFile(position + (preview.mirrored ? 1 : -1)); break;
            case Qt.Key_Right: root.focusFile(position + (preview.mirrored ? -1 : 1)); break;
            case Qt.Key_Home: root.focusFile(0); break;
            case Qt.Key_End: root.focusFile(root.count - 1); break;
            case Qt.Key_Delete:
                if (!event.isAutoRepeat)
                    root.removeFile(position);
                break;
            default: return;
            }
            event.accepted = true;
        }
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 200
        implicitHeight: root.compact ? 44 : 54
        color: ShellTheme.overlay(ShellTheme.primary, 0.08, ShellTheme.card)
        border.color: ShellTheme.outline
        radius: ControlMetrics.fieldRadius
        RowLayout {
            anchors.fill: parent
            anchors.margins: 2
            spacing: 1
            ShellItemDelegate {
                id: preview
                objectName: "emailAttachmentPreview-" + (root.first + entry.index)
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                enabled: !root.locked && !exporter.busy && !root.importing
                activeFocusOnTab: true
                horizontalPadding: 7
                verticalPadding: 1
                Accessible.name: qsTr("Preview %1").arg(entry.modelData.name)
                Accessible.description: [entry.modelData.warning, detail.text,
                    qsTr("Enter to preview and save, Delete to remove")].filter(Boolean).join(" · ")
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
                onClicked: {
                    root.current = entry.position;
                    viewer.showFile(entry.modelData);
                }
                contentItem: ColumnLayout {
                    spacing: 1
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: entry.modelData.name
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                    }
                    Label {
                        id: detail
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: (entry.modelData.warning ? qsTr("Caution · ") : "")
                            + (root.paged ? qsTr("%1 of %2 · ").arg(root.first + entry.index + 1).arg(root.count) : "")
                            + Qt.locale().formattedDataSize(entry.modelData.size, 1)
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        color: entry.modelData.warning ? ShellTheme.warning : ShellTheme.onSurfaceMuted
                    }
                }
            }
            EmailButton {
                objectName: "emailAttachmentRemove-" + (root.first + entry.index)
                Layout.rightMargin: 2
                implicitWidth: 32
                implicitHeight: 32
                horizontalPadding: 0
                enabled: !root.locked && !root.busy
                flat: true
                text: "×"
                font.pixelSize: 19
                Accessible.name: qsTr("Remove %1").arg(entry.modelData.name)
                onClicked: root.removeFile(entry.position)
            }
        }
    }

    EmailAttachmentSave {
        id: exporter
        store: root.store
        locked: root.locked
        onReturnFocus: {
            if (viewer.visible)
                viewer.focusSave();
            else if (saveAllButton.enabled && saveAllButton.visible)
                saveAllButton.forceActiveFocus(Qt.TabFocusReason);
        }
    }

    EmailAttachmentViewer {
        id: viewer
        store: root.store
        saver: exporter
        onClosed: if (!root.locked) root.focusFile(root.current)
    }
}
