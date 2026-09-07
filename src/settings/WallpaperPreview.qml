pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root

    property url imageSource: ""
    property string fit: "cover"
    property string displayName: qsTr("All displays")
    property real displayWidth: 1920
    property real displayHeight: 1080
    property bool checking: false
    readonly property real displayRatio: Math.max(0.4, Math.min(3.6, displayWidth / Math.max(1, displayHeight)))
    readonly property alias imageStatus: previewImage.status
    readonly property real bodyWidth: screenBody.width
    readonly property real bodyHeight: screenBody.height

    implicitHeight: 250
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("Wallpaper draft preview for %1").arg(displayName)
    Accessible.description: qsTr("Preview only. Saving is required to change the desktop.")

    Rectangle {
        id: bezel
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        width: Math.min(root.width, Math.max(0, root.height - 38) * root.displayRatio + 12)
        height: (width - 12) / root.displayRatio + 12
        radius: 14
        color: ShellTheme.outlineStrong

        Rectangle {
            id: screenBody
            objectName: "wallpaperPreviewBody"
            anchors.fill: parent
            anchors.margins: 6
            radius: 8
            color: "black"
            clip: true

            Image {
                id: previewImage
                objectName: "wallpaperPreviewImage"
                anchors.fill: parent
                source: root.imageSource
                asynchronous: true
                cache: false
                sourceSize.width: root.fit === "tile" ? Math.max(1, root.width / 3) : Math.ceil(width * 2)
                sourceSize.height: root.fit === "tile" ? Math.max(1, root.height / 3) : Math.ceil(height * 2)
                fillMode: root.fit === "contain" ? Image.PreserveAspectFit : root.fit === "tile" ? Image.Tile : Image.PreserveAspectCrop
                smooth: true
            }

            ColumnLayout {
                anchors.centerIn: parent
                width: Math.max(0, parent.width - 32)
                spacing: 8
                visible: root.imageSource.toString().length === 0 || previewImage.status === Image.Error
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: root.checking ? qsTr("Checking image…") : previewImage.status === Image.Error ? qsTr("Preview unavailable") : qsTr("Choose your view")
                    color: "white"
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Your desktop stays unchanged until you save.")
                    color: "#bfc4cc"
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                }
            }

            Rectangle {
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.topMargin: 8
                width: Math.max(0, parent.width - 20)
                height: 16
                radius: 5
                color: ShellTheme.card
                opacity: 0.9
                visible: previewImage.status === Image.Ready
                Rectangle {
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 22
                    height: 3
                    radius: 2
                    color: ShellTheme.primary
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 14
                    height: 3
                    radius: 2
                    color: ShellTheme.onSurfaceMuted
                }
            }
        }
    }

    Rectangle {
        anchors.top: bezel.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        width: 24
        height: 14
        color: ShellTheme.outlineStrong
    }
    Rectangle {
        anchors.top: bezel.bottom
        anchors.topMargin: 12
        anchors.horizontalCenter: parent.horizontalCenter
        width: 68
        height: 5
        radius: 3
        color: ShellTheme.outlineStrong
    }
}
