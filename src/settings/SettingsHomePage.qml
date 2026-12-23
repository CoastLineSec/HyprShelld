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

            BarPreview {
                objectName: "homeDesktopPreview"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(implicitHeight, Math.max(176, Math.round(home.height * 0.32)))
                Layout.minimumHeight: Layout.preferredHeight
                barHeight: home.bar.barHeight
                shellBorderEnabled: home.bar.shellBorderEnabled
                shellBorderWidth: home.bar.shellBorderWidth
                shellBorderRadius: home.bar.shellBorderRadius
                shellInnerSpacing: home.bar.shellInnerSpacing
                shellOuterSpacing: home.bar.shellOuterSpacing
                attachmentMode: home.bar.barAttachmentMode
                connectedFrameEnabled: FrameGeometry.appliesToOutput(home.bar.connectedFrameEnabled,
                    home.bar.connectedFrameOutput, home.bar.previewOutputName)
                barVisible: connectedFrameEnabled || !home.bar.standaloneBarOutput
                    || home.bar.standaloneBarOutput === home.bar.previewOutputName
                standaloneBarVisibilityMode: home.bar.standaloneBarVisibilityMode
                maximizedWindow: false
                widgetOrder: home.bar.widgetOrder
                trayPreferences: home.bar.trayPreferences
                railThickness: home.bar.railThickness
                innerRadius: home.bar.innerRadius
                dockPins: home.bar.dockPins
                dockIconSize: home.bar.dockIconSize
                dockItemSpacing: home.bar.dockItemSpacing
                barEdge: connectedFrameEnabled ? home.bar.connectedFrameBarEdge : home.bar.standaloneBarEdge
                dockEdge: connectedFrameEnabled ? home.bar.connectedFrameDockEdge : home.bar.standaloneDockEdge
                dockVisible: home.bar.dockEnabled && home.bar.dockVisible
                    && (connectedFrameEnabled || home.bar.standaloneDockOnPreview)
                visibilityMode: home.bar.dockVisibilityMode
                configurationAvailable: home.bar.coreServiceAvailable
                timeComponentEnabled: home.bar.fallbackClockVisible
                timeShowSeconds: home.bar.timeShowSeconds
                workspaceShowIdentifiers: home.bar.workspaceShowIdentifiers
                workspaceShowNames: home.bar.workspaceShowNames
                workspaceShowApplications: home.bar.workspaceShowApplications
                workspaceMaximumApplications: home.bar.workspaceMaximumApplications
                workspaceOccupiedOnly: home.bar.workspaceOccupiedOnly
                workspaceScrollMode: home.bar.workspaceScrollMode
                workspaceComponentEnabled: home.bar.workspacePreviewEnabled
                animationsEnabled: home.visible && home.bar.previewAnimationsEnabled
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
