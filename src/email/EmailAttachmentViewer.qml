pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: viewer

    required property var store
    required property EmailAttachmentSave saver
    property var file: ({})
    property var content: ({})
    property bool loading: false
    readonly property int page: content.page || 0
    readonly property int pages: content.pageCount || 0
    readonly property string pageLabel: qsTr("Page %1 of %2").arg(page + 1).arg(pages)

    function showFile(item) {
        file = item;
        store.cancelExport();
        loading = true;
        open();
        store.preview(file.id);
    }
    function showPage(index) {
        if (loading || saver.busy || index === page || index < 0 || index >= pages)
            return;
        loading = true;
        store.preview(file.id, index);
    }
    function focusSave() {
        if (visible && !saver.busy)
            saveButton.forceActiveFocus(Qt.TabFocusReason);
    }

    objectName: "emailAttachmentDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(760, parent ? parent.width - 32 : 760)
    height: Math.min(640, parent ? parent.height - 32 : 640)
    modal: true
    focus: true
    title: qsTr("Attachment preview")
    closePolicy: saver.busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    onOpened: focusSave()
    onClosed: {
        file = {};
        content = {};
        loading = false;
    }
    Connections {
        target: viewer.store
        function onPreviewReady(id, content) {
            if (viewer.visible && viewer.file.id === id) {
                viewer.content = content;
                viewer.loading = false;
            }
        }
    }
    Shortcut {
        sequences: [StandardKey.Save]
        enabled: viewer.visible && !viewer.saver.busy
        onActivated: viewer.saver.saveAs(viewer.file)
    }

    contentItem: ColumnLayout {
        spacing: 8
        Keys.onPressed: event => {
            if (!viewer.pages || viewer.saver.busy)
                return;
            switch (event.key) {
            case Qt.Key_PageUp: case Qt.Key_Left: viewer.showPage(viewer.page - 1); break;
            case Qt.Key_PageDown: case Qt.Key_Right: viewer.showPage(viewer.page + 1); break;
            case Qt.Key_Home: viewer.showPage(0); break;
            case Qt.Key_End: viewer.showPage(viewer.pages - 1); break;
            default: return;
            }
            event.accepted = true;
        }
        RowLayout {
            Layout.fillWidth: true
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
                text: Qt.locale().formattedDataSize(viewer.file.size || 0, 1)
                    + (viewer.content.truncated ? qsTr(" · Showing the first 16 KiB") : "")
                color: ShellTheme.onSurfaceMuted
            }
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
            Accessible.role: Accessible.Graphic
            Accessible.name: (viewer.file.name || "") + (viewer.pages ? " · " + viewer.pageLabel : "")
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
            text: viewer.loading ? qsTr("Preparing preview…") : viewer.content.error
                || (viewer.file.size === 0 ? qsTr("This file is empty.") : qsTr("No inline preview is available for this file."))
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
        }
        Label {
            visible: !!text
            Layout.fillWidth: true
            text: viewer.saver.status
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: viewer.saver.failed ? ShellTheme.error : ShellTheme.onSurfaceMuted
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            EmailButton {
                objectName: "emailAttachmentPreviousPage"
                visible: viewer.pages > 1
                enabled: viewer.page > 0 && !viewer.loading && !viewer.saver.busy
                implicitWidth: 36
                horizontalPadding: 0
                text: mirrored ? "›" : "‹"
                font.pixelSize: 22
                Accessible.name: qsTr("Previous page")
                onClicked: viewer.showPage(viewer.page - 1)
            }
            Label {
                objectName: "emailAttachmentPage"
                visible: viewer.pages > 0
                text: viewer.loading ? qsTr("Loading…") : viewer.pageLabel
                color: ShellTheme.onSurface
            }
            EmailButton {
                objectName: "emailAttachmentNextPage"
                visible: viewer.pages > 1
                enabled: viewer.page + 1 < viewer.pages && !viewer.loading && !viewer.saver.busy
                implicitWidth: 36
                horizontalPadding: 0
                text: mirrored ? "‹" : "›"
                font.pixelSize: 22
                Accessible.name: qsTr("Next page")
                onClicked: viewer.showPage(viewer.page + 1)
            }
            Item { Layout.fillWidth: true }
            EmailButton {
                id: saveButton
                objectName: "emailAttachmentSaveAs"
                text: qsTr("Save as…")
                implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
                highlighted: true
                enabled: !viewer.saver.busy
                Accessible.description: qsTr("Save a copy of this attachment · Ctrl+S")
                onClicked: viewer.saver.saveAs(viewer.file)
            }
            EmailButton {
                objectName: "emailAttachmentClose"
                text: qsTr("Close")
                implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
                enabled: !viewer.saver.busy
                onClicked: viewer.close()
            }
        }
    }
}
