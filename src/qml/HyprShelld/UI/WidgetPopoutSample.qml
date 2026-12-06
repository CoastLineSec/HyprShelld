pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

Item {
    id: root

    signal dismissRequested()

    Column {
        anchors.centerIn: parent
        width: Math.max(0, root.width - 24)
        spacing: 4

        Label {
            width: parent.width
            text: qsTr("Widget preview")
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            color: ShellTheme.onSurface
            font.family: ShellTheme.fontFamily
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }

        AbstractButton {
            id: closeButton

            objectName: "closeWidgetPreview"
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(Math.max(88, closeLabel.implicitWidth + 24), parent.width)
            implicitHeight: 40
            text: qsTr("Close")
            hoverEnabled: true
            Accessible.name: qsTr("Close widget preview")
            onClicked: root.dismissRequested()

            contentItem: Text {
                id: closeLabel
                text: closeButton.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                font.family: ShellTheme.fontFamily
                color: ShellTheme.onSurface
            }
            background: Rectangle {
                radius: 8
                color: closeButton.down ? ShellTheme.surfacePressed
                    : closeButton.hovered ? ShellTheme.neutralButtonHover : ShellTheme.neutralButton
                border.width: 1
                border.color: closeButton.visualFocus ? ShellTheme.primary : ShellTheme.outline
            }
        }
    }
}
