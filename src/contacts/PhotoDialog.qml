pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root

    required property var photoTool
    readonly property bool busy: visible || picker.visible
    property string preview: ""
    property string error: ""
    signal chosen(string photo)

    objectName: "contactPhotoDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(410, (parent?.width || 410) - 24)
    title: error ? qsTr("Cannot use this photo") : qsTr("Adjust contact photo")
    modal: true
    closePolicy: Popup.CloseOnEscape

    function pick() {
        picker.open();
    }

    function updatePreview() {
        preview = photoTool.crop(zoom.value, horizontal.value, vertical.value);
        if (!preview)
            error = qsTr("Could not prepare this photo. Choose another file.");
    }

    onClosed: {
        refresh.stop();
        preview = "";
        error = "";
        photoTool.clear();
    }

    Dialogs.FileDialog {
        id: picker
        title: qsTr("Choose a contact photo")
        fileMode: Dialogs.FileDialog.OpenFile
        options: Dialogs.FileDialog.DontResolveSymlinks
        nameFilters: [qsTr("Photos (*.jpg *.jpeg *.png *.JPG *.JPEG *.PNG)")]
        onAccepted: {
            root.error = root.photoTool.load(selectedFile);
            if (!root.error) {
                zoom.value = 1;
                horizontal.value = 0.5;
                vertical.value = 0.5;
                root.updatePreview();
            }
            root.open();
        }
    }

    Timer {
        id: refresh
        interval: 30
        onTriggered: root.updatePreview()
    }

    component Adjustment: ShellSlider {
        Layout.fillWidth: true
        stepSize: 0.01
        onMoved: if (!refresh.running) refresh.start()
    }

    contentItem: ColumnLayout {
        spacing: 10

        Label {
            visible: root.error.length > 0
            Layout.fillWidth: true
            text: root.error
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
        }

        Image {
            visible: !root.error
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredHeight: Math.max(84, Math.min(192, (root.parent?.height || 440) - 300))
            Layout.preferredWidth: Layout.preferredHeight
            source: root.preview
            cache: false
        }

        GridLayout {
            visible: !root.error
            Layout.fillWidth: true
            columns: 2
            rowSpacing: 6
            columnSpacing: 12

            Label { id: zoomLabel; text: qsTr("Zoom"); color: ShellTheme.onSurface }
            Adjustment { id: zoom; from: 1; to: 4; stepSize: 0.05; Accessible.name: zoomLabel.text }
            Label { id: horizontalLabel; text: qsTr("Horizontal"); color: ShellTheme.onSurface }
            Adjustment { id: horizontal; Accessible.name: horizontalLabel.text }
            Label { id: verticalLabel; text: qsTr("Vertical"); color: ShellTheme.onSurface }
            Adjustment { id: vertical; Accessible.name: verticalLabel.text }
        }

        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            ShellButton { text: qsTr("Cancel"); onClicked: root.close() }
            ShellButton {
                text: root.error ? qsTr("Choose another") : qsTr("Use photo")
                highlighted: true
                onClicked: {
                    if (root.error) {
                        root.close();
                        root.pick();
                        return;
                    }
                    root.updatePreview();
                    if (root.preview) {
                        root.chosen(root.preview);
                        root.close();
                    }
                }
            }
        }
    }
}
