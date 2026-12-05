pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root

    required property bool dockEnabled
    required property bool serviceAvailable
    required property bool dockSupported
    required property bool busy
    required property bool barAttached
    required property int borderWidth
    required property int cornerRadius
    property string errorText: ""
    property real contentTopMargin: 28
    readonly property bool controlsEnabled: serviceAvailable && dockSupported && !busy
    signal dockEnabledRequested(bool enabled)
    signal resetRequested()

    objectName: "dockSettingsPage"
    background: Rectangle { color: ShellTheme.canvas }

    ScrollView {
        id: scroll

        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            width: Math.min(scroll.availableWidth, 1028)
            x: (scroll.availableWidth - width) / 2
            spacing: 14

            Label {
                Layout.topMargin: root.contentTopMargin
                Layout.leftMargin: 24
                text: qsTr("Dock")
                color: ShellTheme.onSurface
                font.pixelSize: 28
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }

            Rectangle {
                id: preview

                Layout.fillWidth: true
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                implicitHeight: 160
                color: ShellTheme.well
                border.color: ShellTheme.outline
                radius: 12
                Accessible.role: Accessible.Graphic
                Accessible.name: root.dockEnabled
                    ? qsTr("Desktop preview with the dock centered at the bottom")
                    : qsTr("Desktop preview with the dock hidden")

                Rectangle {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: root.barAttached ? 1 : 8
                    height: 16
                    radius: root.barAttached ? 0 : 4
                    color: ShellTheme.card
                    border.color: ShellTheme.outline
                }

                Rectangle {
                    objectName: "dockPreviewSurface"
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 4
                    visible: root.dockEnabled
                    // Half-size view of the fixed 58-pixel dock and its 8-pixel bottom margin.
                    width: 29
                    height: width
                    radius: Math.min(width / 2, root.cornerRadius / 2)
                    color: ShellTheme.floating
                    border.width: root.borderWidth / 2
                    border.color: ShellTheme.shellBorder
                    Text {
                        anchors.centerIn: parent
                        text: "⚙"
                        color: ShellTheme.onSurface
                        font.pixelSize: 21
                        Accessible.ignored: true
                    }
                }
            }

            Frame {
                Layout.fillWidth: true
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                padding: 18
                background: Rectangle {
                    color: ShellTheme.card
                    border.color: ShellTheme.outline
                    radius: 16
                }

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Switch {
                            objectName: "showDockSwitch"
                            Layout.fillWidth: true
                            implicitHeight: 44
                            text: qsTr("Show dock")
                            checked: root.dockEnabled
                            enabled: root.controlsEnabled
                            onClicked: {
                                root.dockEnabledRequested(checked);
                                checked = Qt.binding(() => root.dockEnabled);
                            }
                        }

                        Button {
                            objectName: "resetDockEnabled"
                            implicitHeight: 44
                            text: qsTr("Reset")
                            enabled: root.controlsEnabled && root.dockEnabled
                            Accessible.name: qsTr("Reset dock visibility")
                            onClicked: root.resetRequested()
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: root.serviceAvailable && root.dockSupported
                            ? ShellTheme.onSurfaceMuted : ShellTheme.warning
                        text: !root.serviceAvailable
                            ? qsTr("Dock preferences are unavailable while the configuration service is offline.")
                            : !root.dockSupported
                                ? qsTr("Update the configuration service to change dock visibility.")
                                : qsTr("Place the Settings launcher at the bottom of each display.")
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: root.errorText.length > 0
                        text: root.errorText
                        textFormat: Text.PlainText
                        color: ShellTheme.error
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                    }
                }
            }
        }
    }
}
