pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    property var desktop: null
    property bool compact: false
    readonly property color surface: compact ? ShellTheme.canvas : ShellTheme.card
    readonly property color accent: (desktop?.editingColors || desktop?.localPalette)
        ? desktop.primary : ShellTheme.appAccent("Settings")
    readonly property string effectiveLabel: effectiveMode === "light" ? qsTr("Light") : qsTr("Dark")
    readonly property real aspect: desktop ? desktop.displayWidth / Math.max(1, desktop.displayHeight) : 16 / 9
    property string mode: "dark"
    property string effectiveMode: "dark"
    property bool serviceAvailable: false
    property bool busy: false
    property string errorText: ""

    signal modeRequested(string mode)

    readonly property int minimumTargetSize: 44
    readonly property var modes: [
        {
            mode: "light",
            label: qsTr("Light"),
            description: qsTr("A calm, low-glare light palette")
        },
        {
            mode: "dark",
            label: qsTr("Dark"),
            description: qsTr("A deep, layered dark palette")
        },
        {
            mode: "automatic",
            label: qsTr("Automatic"),
            description: qsTr("Follow desktop, schedule, or Night Light")
        }
    ]

    objectName: compact ? "desktopModeSelector" : "themeModeSelector"
    padding: compact ? 0 : SettingsMetrics.sectionPadding

    background: SettingsSectionBackground {
        visible: !root.compact
        gradient: null
    }

    contentItem: ColumnLayout {
        spacing: Math.min(14, SettingsMetrics.rowGap)

        RowLayout {
            visible: !root.compact
            Layout.fillWidth: true
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 3

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Color mode")
                    color: root.palette.text
                    font.pixelSize: SettingsMetrics.headingSize
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }

                Label {
                    Layout.fillWidth: true
                    text: root.desktop?.pending ? qsTr("Unsaved preview") : qsTr("Choose a look for Settings and the desktop shell.")
                    color: root.palette.placeholderText
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
            }

            Label {
                objectName: "themeAutomaticEffectiveBadge"
                visible: root.mode === "automatic"
                text: root.effectiveMode === "light"
                    ? qsTr("Using Light") : qsTr("Using Dark")
                color: root.palette.highlight
                font.pixelSize: 12
                font.weight: Font.DemiBold
                leftPadding: 9
                rightPadding: 9
                topPadding: 5
                bottomPadding: 5

                background: Rectangle {
                    radius: 10
                    color: Qt.rgba(
                        root.palette.highlight.r,
                        root.palette.highlight.g,
                        root.palette.highlight.b,
                        0.13
                    )
                    border.color: root.palette.highlight
                }
            }
        }

        GridLayout {
            id: modeGrid

            Layout.fillWidth: true
            columns: 3
            uniformCellWidths: true
            uniformCellHeights: true
            columnSpacing: root.compact ? 18 : 14
            rowSpacing: 10

            Repeater {
                id: modeRepeater
                model: root.modes

                delegate: SettingsChoiceButton {
                    id: modeButton

                    required property var modelData
                    group: modeRepeater
                    objectName: (root.compact ? "desktopMode-" : "themeMode-") + modelData.mode
                    padding: 0
                    Layout.preferredWidth: 1
                    text: modelData.label
                    description: modelData.description
                    checked: root.mode === modelData.mode
                    enabled: root.serviceAvailable && !root.busy
                    Accessible.description: modelData.mode === "automatic"
                        ? qsTr("Use the selected automatic source. Currently using %1.")
                              .arg(root.effectiveMode === "light" ? qsTr("Light") : qsTr("Dark"))
                        : description

                    onClicked: root.modeRequested(modelData.mode)

                    background: Rectangle {
                        anchors.fill: parent
                        anchors.margins: -3
                        color: "transparent"
                        radius: ControlMetrics.fieldRadius
                        border.width: ControlMetrics.highContrast && modeButton.checked ? 2 : 0
                        border.color: ShellTheme.onSurface

                        Rectangle {
                            objectName: modeButton.objectName + "Focus"
                            visible: modeButton.visualFocus
                            anchors.fill: parent
                            anchors.margins: -2
                            radius: parent.radius + 2
                            color: "transparent"
                            border.width: ControlMetrics.focusWidth
                            border.color: ControlMetrics.focusColor
                        }
                    }

                    contentItem: ColumnLayout {
                        spacing: 9

                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.min(root.compact ? 145 : 108, width / Math.max(0.1, root.aspect))

                            DesktopMiniature {
                                id: mini
                                objectName: modeButton.objectName + "Preview"
                                anchors.centerIn: parent
                                width: Math.min(parent.width, parent.height * root.aspect)
                                height: width / Math.max(0.1, root.aspect)
                                desktop: root.desktop
                                mode: modeButton.modelData.mode
                                cornerSurface: root.surface
                                cornerRadius: Math.min(ControlMetrics.precise ? 6 : 12, width / 4, height / 4)
                            }
                            Rectangle {
                                objectName: modeButton.objectName + "Outline"
                                anchors.fill: mini
                                radius: mini.cornerRadius
                                antialiasing: true
                                color: "transparent"
                                border.width: modeButton.checked ? 2 : 1
                                border.color: ControlMetrics.highContrast ? ShellTheme.onSurface
                                    : modeButton.checked || modeButton.hovered ? root.accent : ShellTheme.divider
                            }
                            Rectangle {
                                visible: modeButton.checked
                                anchors.right: mini.right
                                anchors.bottom: mini.bottom
                                anchors.margins: Math.min(8, mini.width / 10, mini.height / 10)
                                width: Math.min(22, mini.width * 0.8, mini.height * 0.8)
                                height: width
                                radius: width / 2
                                color: root.accent
                                ShellGlyph {
                                    anchors.centerIn: parent
                                    name: "check"
                                    size: Math.min(16, parent.width)
                                    color: root.desktop?.colorFor(ShellTheme.effectiveMode, "onPrimary")
                                        ?? ShellTheme.primaryForeground
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.compact && modeButton.checked && modeButton.modelData.mode === "automatic"
                                ? qsTr("Automatic · %1").arg(root.effectiveLabel) : modeButton.text
                            Accessible.ignored: true
                            color: modeButton.checked && !ControlMetrics.highContrast ? root.accent : modeButton.detailColor
                            font.pixelSize: 13
                            font.weight: modeButton.checked ? Font.DemiBold : Font.Medium
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }

        Label {
            objectName: root.compact ? "desktopModeError" : "themeModeError"
            Layout.fillWidth: true
            visible: !root.serviceAvailable || root.errorText.length > 0
            text: root.errorText.length > 0
                ? root.errorText
                : qsTr("The settings service is unavailable. Your current display mode is still being used.")
            color: root.errorText.length > 0
                ? ShellTheme.errorContainerForeground : root.palette.placeholderText
            font.pixelSize: 12
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: root.errorText.length > 0
                ? Accessible.AlertMessage : Accessible.StaticText
            Accessible.name: text

            background: Rectangle {
                visible: root.errorText.length > 0
                radius: 8
                color: ShellTheme.errorContainer
                border.color: ShellTheme.errorOutline
            }
            leftPadding: root.errorText.length > 0 ? 10 : 0
            rightPadding: root.errorText.length > 0 ? 10 : 0
            topPadding: root.errorText.length > 0 ? 8 : 0
            bottomPadding: root.errorText.length > 0 ? 8 : 0
        }
    }
}
