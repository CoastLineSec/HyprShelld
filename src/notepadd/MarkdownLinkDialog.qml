pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: confirmLink
    property string destination: ""
    signal failed(string reason)
    title: qsTr("Open link in browser?")
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(460, parent.width - 32)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    onClosed: destination = ""
    contentItem: ColumnLayout {
        spacing: 12
        ShellScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(120, address.implicitHeight)
            clip: true
            contentWidth: availableWidth
            Label {
                id: address
                objectName: "markdownAddress"
                width: parent.width - 12
                textFormat: Text.PlainText
                text: confirmLink.destination
                color: ShellTheme.onSurface
                wrapMode: Text.WrapAnywhere
            }
        }
        RowLayout {
            Item { Layout.fillWidth: true }
            ShellButton {
                objectName: "cancelMarkdownLink"
                text: qsTr("Cancel")
                onClicked: confirmLink.reject()
            }
            ShellButton {
                objectName: "openMarkdownLink"
                text: qsTr("Open link")
                onClicked: {
                    const link = confirmLink.destination;
                    confirmLink.close();
                    if (!Qt.openUrlExternally(link))
                        confirmLink.failed(qsTr("Could not open that address in the browser."));
                }
            }
        }
    }
}
