pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root

    required property bool framePage
    required property bool dockEnabled
    required property bool connectedFrameEnabled
    required property bool dockVisible
    required property bool serviceAvailable
    required property bool preferenceSupported
    required property bool busy
    required property bool barAttached
    required property int barHeight
    required property int outerSpacing
    required property int borderWidth
    required property int cornerRadius
    property string errorText: ""
    property real contentTopMargin: 28
    readonly property bool controlsEnabled: serviceAvailable && preferenceSupported && !busy
    readonly property bool savedValue: framePage ? connectedFrameEnabled : dockEnabled
    signal preferenceRequested(bool enabled)
    signal resetRequested()

    objectName: framePage ? "frameSettingsPage" : "dockSettingsPage"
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
                text: root.framePage ? qsTr("Frame") : qsTr("Dock")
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
                readonly property real desktopScale: 0.5
                color: Qt.tint(ShellTheme.well, Qt.rgba(ShellTheme.primary.r,
                    ShellTheme.primary.g, ShellTheme.primary.b, 0.18))
                clip: true
                Accessible.role: Accessible.Graphic
                Accessible.name: root.connectedFrameEnabled
                    ? (root.dockVisible ? qsTr("Desktop preview with the bar and dock joined to the frame")
                                        : qsTr("Desktop preview with the bar joined to the frame"))
                    : (root.dockVisible ? qsTr("Desktop preview with a bar and a separate bottom dock")
                                        : qsTr("Desktop preview with the bar only"))

                Bar {
                    id: previewBar
                    objectName: "layoutPreviewBar"
                    readonly property real inset: attachedToTopEdge ? 0 : root.outerSpacing * preview.desktopScale
                    x: inset
                    y: inset
                    width: Math.max(0, preview.width - 2 * inset) / preview.desktopScale
                    scale: preview.desktopScale
                    transformOrigin: Item.TopLeft
                    barHeight: root.barHeight
                    shellBorderEnabled: root.borderWidth > 0
                    shellBorderWidth: root.borderWidth
                    shellBorderRadius: root.cornerRadius
                    connectedFrameEnabled: root.connectedFrameEnabled
                    attachedToTopEdge: connectedFrameEnabled || root.barAttached
                    configurationAvailable: root.serviceAvailable
                    screenName: qsTr("Preview")
                    animationsEnabled: false
                    Accessible.ignored: true
                }

                DesktopEdgesPreview {
                    anchors.fill: parent
                    connectedFrame: root.connectedFrameEnabled
                    dockVisible: root.dockVisible
                    desktopScale: preview.desktopScale
                    renderedBarHeight: previewBar.implicitHeight
                    borderWidth: root.borderWidth
                    cornerRadius: root.cornerRadius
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
                            objectName: root.framePage ? "connectedFrameSwitch" : "showDockSwitch"
                            Layout.fillWidth: true
                            implicitHeight: 44
                            text: root.framePage ? qsTr("Connected frame") : qsTr("Show dock")
                            checked: root.savedValue
                            enabled: root.controlsEnabled
                            onClicked: {
                                root.preferenceRequested(checked);
                                checked = Qt.binding(() => root.savedValue);
                            }
                        }

                        Button {
                            objectName: root.framePage ? "resetConnectedFrame" : "resetDockEnabled"
                            implicitHeight: 44
                            text: qsTr("Reset")
                            enabled: root.controlsEnabled && root.savedValue
                            Accessible.name: root.framePage ? qsTr("Reset connected frame") : qsTr("Reset dock visibility")
                            onClicked: root.resetRequested()
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: root.serviceAvailable && root.preferenceSupported
                            ? ShellTheme.onSurfaceMuted : ShellTheme.warning
                        text: !root.serviceAvailable
                            ? qsTr("Preferences are unavailable while the configuration service is offline.")
                            : !root.preferenceSupported
                                ? qsTr("Update the configuration service to change this preference.")
                                : root.framePage ? qsTr("Join the bar and any visible dock around each display.")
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
