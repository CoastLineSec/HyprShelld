pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import HyprShelld.UI

// Keep both actions directly in the accessibility tree, outside a button box's ListView.
Item {
    id: root

    required property string cancelName
    required property string actionName
    required property string actionText
    required property bool actionEnabled
    property bool actionFirst: false
    property bool highlightAction: true
    signal cancelled()
    signal triggered()

    function focusCancel() {
        cancel.forceActiveFocus(Qt.TabFocusReason);
    }

    implicitWidth: buttons.implicitWidth + 24
    implicitHeight: buttons.implicitHeight + 24

    component FooterButton: ShellButton {
        Layout.fillWidth: true
        Accessible.role: Accessible.Button
        Accessible.name: text
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
    }

    RowLayout {
        id: buttons
        anchors.fill: parent
        anchors.margins: 12
        spacing: 1
        uniformCellSizes: true
        layoutDirection: root.actionFirst ? Qt.RightToLeft : Qt.LeftToRight

        FooterButton {
            id: cancel
            objectName: root.cancelName
            text: qsTr("Cancel")
            onClicked: root.cancelled()
        }
        FooterButton {
            objectName: root.actionName
            text: root.actionText
            enabled: root.actionEnabled
            highlighted: root.highlightAction
            onClicked: root.triggered()
        }
    }
}
