pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

Item {
    id: root

    signal dismissRequested()

    Column {
        id: contentColumn
        anchors.centerIn: parent
        width: Math.max(0, root.width - 24)
        spacing: root.height < 64 ? 2 : 4

        Label {
            id: heading
            visible: root.height >= 44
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
            implicitHeight: Math.min(40, Math.max(0, root.height - 4
                - (heading.visible ? heading.implicitHeight + contentColumn.spacing : 0)))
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
                radius: ControlMetrics.radius(height)
                color: closeButton.down ? ShellTheme.surfacePressed
                    : closeButton.hovered ? ShellTheme.neutralButtonHover : ShellTheme.neutralButton
                border.width: closeButton.visualFocus ? 1 : ControlMetrics.borderWidth
                border.color: closeButton.visualFocus || (ControlMetrics.precise && closeButton.hovered)
                    ? ShellTheme.primary : ShellTheme.outline
            }
        }
    }
}
