pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    required property var configuration
    readonly property bool supported: configuration.available && configuration.controlStyleSupported
    readonly property bool editable: supported && !configuration.busy
    readonly property string errorText: configuration.lastErrorOperation === "control-style"
        ? configuration.lastErrorMessage : ""
    readonly property var styles: [
        { key: "simple", name: qsTr("Simple"), description: qsTr("Soft groups") },
        { key: "fluid", name: qsTr("Fluid"), description: qsTr("Rounded layers") },
        { key: "structured", name: qsTr("Structured"), description: qsTr("Distinct rows") },
        { key: "precise", name: qsTr("Precise"), description: qsTr("Compact outlines") }
    ]

    signal revealRequested(Item option)
    property string requestedStyle: ""

    function select(style) {
        if (!editable || style === configuration.controlStyle)
            return;
        requestedStyle = style;
        configuration.setControlStyle(style);
    }

    onErrorTextChanged: if (errorText) requestedStyle = ""

    objectName: "controlStylePicker"
    padding: SettingsMetrics.sectionPadding
    background: SettingsSectionBackground {}

    contentItem: ColumnLayout {
        spacing: Math.min(14, SettingsMetrics.rowGap)

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 3

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Control style")
                    font.pixelSize: SettingsMetrics.headingSize
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.Heading
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Choose a style for shell controls, apps and managed Hyprland dialogs. Settings also adapts its sidebar, tabs and spacing.")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
            }

            ShellButton {
                objectName: "controlStyleReset"
                implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
                text: qsTr("Reset")
                Accessible.name: qsTr("Reset control style to Simple")
                enabled: root.editable && root.configuration.controlStyle !== "simple"
                onClicked: root.configuration.resetControlStyle()
            }
        }

        GridLayout {
            id: grid
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            columns: root.availableWidth >= 566 ? 4 : root.availableWidth >= 278 ? 2 : 1
            uniformCellWidths: true
            uniformCellHeights: true
            columnSpacing: 10
            rowSpacing: 10

            Repeater {
                id: choices
                model: root.styles

                delegate: SettingsChoiceButton {
                    id: option

                    required property var modelData
                    group: choices
                    rowStep: grid.columns === choices.count ? 1 : grid.columns
                    objectName: "controlStyle-" + modelData.key
                    Layout.fillHeight: true
                    padding: 12
                    text: modelData.name
                    description: modelData.description
                    enabled: root.editable
                    checked: root.configuration.controlStyle === modelData.key

                    onClicked: root.select(modelData.key)
                    onActiveFocusChanged: if (activeFocus) root.revealRequested(option)
                    onCheckedChanged: {
                        if (checked && root.requestedStyle === modelData.key) {
                            root.requestedStyle = "";
                            root.revealRequested(option);
                        }
                    }

                    contentItem: ColumnLayout {
                        spacing: 4
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.bottomMargin: 4
                            spacing: 8
                            ShellSwitchIndicator {
                                objectName: option.objectName + "-on"
                                controlStyle: option.modelData.key
                                mirrored: option.mirrored
                                checked: true
                                Accessible.ignored: true
                            }
                            ShellSwitchIndicator {
                                objectName: option.objectName + "-off"
                                controlStyle: option.modelData.key
                                mirrored: option.mirrored
                                checked: false
                                Accessible.ignored: true
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: option.checked ? qsTr("✓ %1").arg(option.modelData.name) : option.modelData.name
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            color: option.checked && option.enabled && !SettingsMetrics.highContrast
                                ? ShellTheme.accentText : option.labelColor
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            Accessible.ignored: true
                        }
                        Label {
                            Layout.fillWidth: true
                            text: option.description
                            horizontalAlignment: Text.AlignHCenter
                            color: option.detailColor
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }

        Label {
            objectName: "controlStyleStatus"
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.errorText || (root.supported ? ""
                : qsTr("Control styles are unavailable. Check that the settings service is running and up to date."))
            color: root.errorText ? ShellTheme.error : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: root.errorText ? Accessible.AlertMessage : Accessible.StaticText
            Accessible.name: text
        }
    }
}
