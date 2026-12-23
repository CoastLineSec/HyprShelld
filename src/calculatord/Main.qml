pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root
    required property var calculator
    property bool lifecycleBlocked: false
    readonly property bool unsavedChanges: false

    title: qsTr("Calculator")
    minimumWidth: 352
    minimumHeight: 522
    width: Math.max(minimumWidth, Math.min(448, Screen.desktopAvailableWidth - 64))
    height: Math.max(minimumHeight, Math.min(626, Screen.desktopAvailableHeight - 64))
    visible: true
    color: ShellTheme.canvas
    palette: ShellPalette {}
    font.family: ShellTheme.fontFamily
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding {
        target: ControlMetrics
        property: "animationsEnabled"
        value: CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
    }

    Shortcut {
        sequence: "Ctrl+H"
        enabled: !root.lifecycleBlocked
        onActivated: historyButton.toggle()
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8
        enabled: !root.lifecycleBlocked
        RowLayout {
            Layout.fillWidth: true
            Label {
                text: historyButton.checked ? qsTr("History") : qsTr("Standard")
                Layout.fillWidth: true
                color: ShellTheme.onBackground
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }
            ShellButton {
                id: historyButton
                objectName: "calculatorHistory"
                text: checked ? qsTr("Back") : root.calculator.historyError ? qsTr("History ⚠") : qsTr("History")
                checkable: true
                flat: true
                onCheckedChanged: {
                    if (checked)
                        history.forceActiveFocus();
                    else
                        standard.edit();
                }
            }
        }
        StandardPage {
            id: standard
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            visible: !historyButton.checked
            calculator: root.calculator
        }
        HistoryPage {
            id: history
            visible: historyButton.checked
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            calculator: root.calculator
            onReturnRequested: historyButton.checked = false
        }
    }
}
