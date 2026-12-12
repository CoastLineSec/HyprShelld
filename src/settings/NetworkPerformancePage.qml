pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import HyprShelld.Client

ScrollView {
    id: root
    signal backRequested()
    contentWidth: availableWidth
    ColumnLayout {
        width: root.availableWidth
        spacing: 14
        ShellButton {
            Layout.leftMargin: 24
            Layout.topMargin: 24
            text: qsTr("Back to Network")
            onClicked: root.backRequested()
        }
        NetworkTrafficPanel {
            Layout.fillWidth: true
            Layout.margins: 24
            settingsPage: true
            interfaceName: connection.interfaceName
            NetworkClient { id: connection; active: root.visible }
        }
    }
}
