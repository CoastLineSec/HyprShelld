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
    readonly property bool busy: importing || picker.visible || viewer.visible
    readonly property string error: store ? store.error : ""
    readonly property var files: store ? Array.from(store.items) : []
    readonly property int count: files.length
    readonly property int columns: width >= 820 ? 3 : width >= 630 ? 2 : 1
    readonly property bool paged: count > columns
    readonly property string limits: store ? qsTr("%1 files · %2 MiB each · %3 MiB total")
        .arg(store.fileLimit).arg(store.byteLimit / 1048576).arg(store.totalLimit / 1048576) : ""
    property int offset: 0
    readonly property int first: Math.min(offset, Math.max(0, count - columns))
    property int previousCount: 0
    signal edited()

    implicitHeight: row.implicitHeight
    Component.onCompleted: previousCount = count

    function addFiles(urls) {
        if (store && !locked && !importing)
            store.addFiles(urls);
    }
    function cancel() {
        if (picker.visible)
            picker.close();
        if (viewer.visible)
            viewer.close();
        if (importing)
            store.cancelImport();
    }

    Connections {
        target: root.store
        function onEdited() {
            root.offset = root.count > root.previousCount ? Math.max(0, root.count - root.columns) : root.first;
            root.previousCount = root.count;
            root.edited();
        }
        function onPreviewReady(id, content) {
            if (viewer.visible && viewer.file.id === id) {
                viewer.content = content;
                viewer.loading = false;
            }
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
            implicitWidth: contentItem.implicitWidth + 22
            Accessible.description: root.limits
            onClicked: picker.open()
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
            onClicked: root.offset = Math.max(0, root.first - root.columns)
        }
        Repeater {
            model: root.files.slice(root.first, root.first + root.columns)
            Rectangle {
                id: entry
                required property var modelData
                required property int index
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
                        objectName: "emailAttachmentPreview-" + (root.first + entry.index)
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumWidth: 0
                        enabled: !root.locked
                        horizontalPadding: 7
                        verticalPadding: 1
                        Accessible.name: qsTr("Preview %1").arg(entry.modelData.name)
                        Accessible.description: detail.text
                        onClicked: {
                            viewer.file = entry.modelData;
                            viewer.loading = true;
                            viewer.open();
                            root.store.preview(entry.modelData.id);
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
                                text: (root.paged ? qsTr("%1 of %2 · ").arg(root.first + entry.index + 1).arg(root.count) : "")
                                    + Qt.locale().formattedDataSize(entry.modelData.size, 1)
                                font.pixelSize: 12
                                elide: Text.ElideRight
                                color: ShellTheme.onSurfaceMuted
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
                        onClicked: root.store.remove(entry.modelData.id)
                    }
                }
            }
        }
        PageButton {
            objectName: "emailNextAttachment"
            text: mirrored ? "‹" : "›"
            Accessible.name: qsTr("Next attachment")
            enabled: root.first + root.columns < root.count
            onClicked: root.offset = Math.min(root.count - root.columns, root.first + root.columns)
        }
    }

    ShellAppDialog {
        id: viewer
        objectName: "emailAttachmentDialog"
        property var file: ({})
        property var content: ({})
        property bool loading: false
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(720, parent ? parent.width - 32 : 720)
        height: Math.min(560, parent ? parent.height - 32 : 560)
        modal: true
        focus: true
        title: qsTr("Attachment preview")
        standardButtons: Dialog.Close
        closePolicy: Popup.CloseOnEscape
        onClosed: {
            file = {};
            content = {};
        }
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: viewer.file.name || ""
                textFormat: Text.PlainText
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
                color: ShellTheme.onSurface
            }
            Label {
                Layout.fillWidth: true
                text: Qt.locale().formattedDataSize(viewer.file.size || 0, 1)
                    + (viewer.content.truncated ? qsTr(" · Showing the first 16 KiB") : "")
                color: ShellTheme.onSurfaceMuted
            }
            Image {
                objectName: "emailAttachmentImage"
                visible: !!viewer.content.image
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                fillMode: Image.PreserveAspectFit
                source: viewer.content.image || ""
                cache: false
                Accessible.name: viewer.file.name || ""
            }
            ShellScrollView {
                visible: !!viewer.content.text
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ShellTextArea {
                    objectName: "emailAttachmentText"
                    text: viewer.content.text || ""
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    padding: 12
                    readOnly: true
                    selectByMouse: true
                }
            }
            Label {
                visible: !viewer.content.image && !viewer.content.text
                Layout.fillHeight: true
                Layout.fillWidth: true
                text: viewer.loading ? qsTr("Preparing preview…")
                    : viewer.file.size === 0 ? qsTr("This file is empty.") : qsTr("No inline preview is available for this file.")
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
            }
        }
    }
}
