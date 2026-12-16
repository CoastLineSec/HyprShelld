pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import HyprShelld.Client

SettingsScrollView {
    id: root
    signal backRequested()
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ColumnLayout {
        width: Math.max(0, Math.min(root.availableWidth, 1028) - 2 * SettingsMetrics.pageInset)
        x: (root.availableWidth - width) / 2
        spacing: SettingsMetrics.sectionGap
        ShellButton {
            Layout.topMargin: SettingsMetrics.pageTop
            text: qsTr("Back to Network")
            onClicked: root.backRequested()
        }
        NetworkTrafficPanel {
            Layout.fillWidth: true
            Layout.bottomMargin: 24
            settingsPage: true
            interfaceName: connection.interfaceName
            NetworkClient { id: connection; active: root.visible }
        }
    }
}
