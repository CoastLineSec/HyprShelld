pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsScrollView {
    id: home

    required property BarSettingsPage bar
    signal navigate(string destination, string anchor)
    signal searchRequested()

    objectName: "settingsHomePage"
    contentWidth: availableWidth
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    ColumnLayout {
        width: home.availableWidth
        spacing: SettingsMetrics.sectionGap

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: SettingsMetrics.pageTop
            Layout.leftMargin: SettingsMetrics.pageInset
            Layout.rightMargin: SettingsMetrics.pageInset

            Label {
                text: qsTr("Home")
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pixelSize: SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
                color: ShellTheme.onBackground
                Accessible.role: Accessible.Heading
            }
            ShellButton {
                text: qsTr("Search settings")
                onClicked: home.searchRequested()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: SettingsMetrics.pageInset
            Layout.rightMargin: SettingsMetrics.pageInset
            spacing: 10

            Label {
                Layout.fillWidth: true
                text: !home.bar.coreServiceAvailable ? qsTr("Desktop preview · Settings service unavailable")
                    : home.bar.previewOutputName ? qsTr("Desktop preview · %1").arg(home.bar.previewOutputName)
                    : qsTr("Desktop preview")
                textFormat: Text.PlainText
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
            }

            DesktopMiniature {
                objectName: "homeDesktopPreview"
                desktop: home.bar.desktop
                layoutPreview: true
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(345, Math.max(176, Math.round(home.height * 0.49)))
                Layout.minimumHeight: Layout.preferredHeight
            }
        }

        Label {
            Layout.leftMargin: SettingsMetrics.pageInset
            text: qsTr("Common settings")
            font.pixelSize: SettingsMetrics.headingSize
            font.weight: Font.DemiBold
            color: ShellTheme.onBackground
            Accessible.role: Accessible.Heading
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.margins: SettingsMetrics.pageInset
            Layout.topMargin: 0
            columns: width >= 700 ? 3 : width >= 380 ? 2 : 1
            uniformCellWidths: true
            rowSpacing: SettingsMetrics.rowGap
            columnSpacing: SettingsMetrics.rowGap

            Repeater {
                objectName: "homeLinks"
                model: [
                    [qsTr("Bar & widgets"), "bar", "widgets"],
                    [qsTr("Appearance"), "appearance", "visuals"],
                    [qsTr("Displays"), "displays", ""],
                    [qsTr("Keyboard & mouse"), "input", "global"],
                    [qsTr("Network"), "network", ""],
                    [qsTr("Audio"), "audio", ""],
                    [qsTr("Lock & login"), "lock-login", ""],
                    [qsTr("Online accounts"), "online-accounts", ""],
                    [qsTr("Desktop services"), "services", ""]
                ]
                delegate: ShellButton {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.minimumHeight: 46
                    Layout.minimumWidth: 0
                    objectName: "homeLink-" + modelData[1]
                    text: modelData[0].replace(/&/g, "&&")
                    Accessible.name: modelData[0]
                    onClicked: home.navigate(modelData[1], modelData[2])
                }
            }
        }
    }
}
