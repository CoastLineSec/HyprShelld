pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

Row {
    id: root

    required property string token
    required property list<string> labels
    property bool banner: withDismiss
    readonly property alias dismissButton: dismiss
    readonly property int actionWidth: Math.max(0, Math.floor((width - (withDismiss ? dismiss.width + spacing : 0)
        - (labels.length - 1) * spacing) / Math.max(1, labels.length)))
    property bool withDismiss: false
    property Item previousFocus: null
    property Item nextFocus: null
    readonly property Item firstButton: buttons.count ? buttons.itemAt(0) : null
    signal invoked(string token, int index)
    signal dismissed(string token)

    height: 28
    spacing: 4
    visible: !!token && (withDismiss || labels.length > 0)
    enabled: visible && width > 0

    Repeater {
        id: buttons

        model: root.labels.length
        delegate: AbstractButton {
            id: button

            required property int index
            property string pressedToken: ""
            objectName: "notificationAction-" + index
            width: root.actionWidth
            height: root.height
            padding: 0
            focusPolicy: root.banner ? Qt.NoFocus : Qt.TabFocus
            text: root.labels[index] ?? ""
            hoverEnabled: true
            Accessible.name: text
            KeyNavigation.tab: index + 1 < buttons.count ? buttons.itemAt(index + 1) : root.nextFocus
            KeyNavigation.backtab: index > 0 ? buttons.itemAt(index - 1) : root.previousFocus
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            onPressed: pressedToken = root.token
            onClicked: {
                if (pressedToken === root.token)
                    root.invoked(pressedToken, index);
            }
            contentItem: Text {
                text: button.text
                textFormat: Text.PlainText
                font.family: ShellTheme.fontFamily
                font.pixelSize: 12
                font.weight: Font.DemiBold
                color: ShellTheme.accentText
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                maximumLineCount: 1
            }
            background: ControlSurface {
                pressed: button.down
                hovered: button.hovered
                focused: button.visualFocus
            }
        }
    }

    AbstractButton {
        id: dismiss

        property string pressedToken: ""
        objectName: "dismissBanner"
        visible: root.withDismiss
        width: 28
        height: root.height
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        Accessible.name: qsTr("Dismiss notification")
        onPressed: pressedToken = root.token
        onClicked: {
            if (pressedToken === root.token)
                root.dismissed(pressedToken);
        }
        contentItem: Text {
            text: "×"
            font.family: ShellTheme.fontFamily
            font.pixelSize: 19
            color: ShellTheme.onSurface
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: ControlSurface {
            flat: true
            pressed: dismiss.down
            hovered: dismiss.hovered
        }
    }
}
