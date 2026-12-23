pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client
import HyprShelld.UI

BarWidgetSettingsDialog {
    id: root

    required property string barEdge
    required property int barHeight
    readonly property bool vertical: FrameGeometry.vertical(barEdge)
    property string customField
    readonly property ColorPicker colorPicker: picker.item as ColorPicker
    readonly property var defaults: PrivacyIndicatorWidgetSettings.defaults
    readonly property var sampleSettings: validDraft ? draft : defaults
    readonly property var roles: Array.from(PrivacyIndicatorWidgetSettings.colors)
    readonly property var names: ({
        gray: qsTr("Gray"), amber: qsTr("Amber"), primary: qsTr("Primary"),
        secondary: qsTr("Secondary"), tertiary: qsTr("Tertiary"), companion: qsTr("Companion"),
        monochrome: qsTr("Monochrome"), success: qsTr("Success"), warning: qsTr("Warning"), error: qsTr("Error")
    })

    objectName: "barPrivacyWidgetDialog"
    title: qsTr("Privacy Indicator widget")
    saveButtonName: "saveBarPrivacyWidget"
    current: {
        if (!savedSettings)
            return null;
        const values = Object.assign({}, defaults, savedSettings);
        return PrivacyIndicatorWidgetSettings.valid(values) ? values : null;
    }
    validDraft: PrivacyIndicatorWidgetSettings.valid(draft)
    onEditableChanged: if (!editable && colorPicker?.visible) colorPicker.reject()

    function setValue(key, value) {
        if (editable)
            draft = Object.assign({}, draft, { [key]: value });
    }

    Loader {
        id: picker
        active: root.visible
        sourceComponent: ColorPicker {
            objectName: "barPrivacyColorPicker"
            parent: Overlay.overlay
            allowAlpha: false
            screenPickingAvailable: false
            onColorAccepted: color => root.setValue(root.customField, color.toString().toLowerCase())
            onCopyRequested: text => errorMessage = ColorClient.copyText(text) ? "" : qsTr("The color could not be copied.")
        }
    }

    component ColorRow: SettingsRow {
        id: row
        required property string field
        readonly property string token: root.sampleSettings[field]
        readonly property color swatch: PrivacyIndicatorWidgetSettings.color(token, ShellTheme)
        readonly property int index: token.startsWith("#") ? root.roles.length : root.roles.indexOf(token)

        function chooseCustom() {
            if (enabled && root.colorPicker) {
                root.customField = field;
                root.colorPicker.begin(swatch);
            }
        }

        Layout.fillWidth: true
        enabled: root.editable

        ShellButton {
            objectName: "privacySwatch-" + row.field
            Layout.preferredHeight: row.minimumTargetSize
            Layout.preferredWidth: row.minimumTargetSize
            Accessible.name: qsTr("Choose custom %1").arg(row.title.toLowerCase())
            Accessible.description: row.swatch.toString()
            onClicked: row.chooseCustom()
            contentItem: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: 20
                    height: width
                    radius: width / 2
                    border.color: ShellTheme.outline
                    color: row.swatch
                }
            }
        }

        ShellComboBox {
            objectName: "privacyColor-" + row.field
            Layout.preferredHeight: row.minimumTargetSize
            Layout.preferredWidth: 168
            Layout.minimumWidth: 112
            Accessible.name: row.title
            model: root.roles.map(role => root.names[role]).concat([qsTr("Custom…")])
            currentIndex: row.index
            onActivated: index => {
                if (index === root.roles.length)
                    row.chooseCustom();
                else if (index >= 0 && index < root.roles.length)
                    root.setValue(row.field, root.roles[index]);
                currentIndex = Qt.binding(() => row.index);
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 12

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            uniformCellSizes: true
            spacing: root.vertical ? 48 : 24
            Repeater {
                model: [false, true]
                delegate: ColumnLayout {
                    id: example
                    required property bool modelData
                    readonly property var apps: modelData ? ["Preview"] : []
                    Layout.fillHeight: true
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: example.modelData ? qsTr("Capturing") : qsTr("Idle")
                        color: ShellTheme.onSurfaceMuted
                    }
                    PrivacyIndicatorStrip {
                        objectName: example.modelData ? "privacyCapturePreview" : "privacyIdlePreview"
                        visible: length > 0
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: root.vertical ? root.barHeight : implicitWidth
                        Layout.preferredHeight: root.vertical ? implicitHeight : root.barHeight
                        interactive: false
                        edge: root.barEdge
                        monitor: ({
                            available: true, active: example.modelData, applications: example.apps,
                            devicesAvailable: true, microphoneApplications: example.apps, cameraApplications: example.apps,
                            usbCameraAvailable: true, usbCameraCount: 0
                        })
                        displaySettings: root.sampleSettings
                    }
                    Label {
                        visible: !example.modelData && !root.sampleSettings.showIdle
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillHeight: true
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("Hidden")
                        color: ShellTheme.onSurface
                    }
                }
            }
        }

        SettingsScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: rows.implicitHeight
            Layout.minimumHeight: 0
            clip: true
            contentWidth: availableWidth
            contentHeight: rows.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                id: rows
                width: Math.max(0, scroll.availableWidth - scroll.effectiveScrollBarWidth)
                SettingsToggleRow {
                    Layout.fillWidth: true
                    enabled: root.editable
                    title: qsTr("Show idle icons")
                    description: qsTr("Keep the screen, microphone and camera icons visible when idle.")
                    controlObjectName: "privacyShowIdle"
                    checked: root.sampleSettings.showIdle
                    onValueModified: value => root.setValue("showIdle", value)
                }
                SettingsToggleRow {
                    Layout.fillWidth: true
                    enabled: root.editable
                    title: qsTr("Check USB cameras")
                    description: qsTr("Detect activity on supported USB cameras without reading images. The app name may be unavailable.")
                    controlObjectName: "privacyCheckUsbCameras"
                    checked: root.sampleSettings.checkUsbCameras
                    onValueModified: value => root.setValue("checkUsbCameras", value)
                }
                ColorRow { field: "idleColor"; title: qsTr("Idle color") }
                ColorRow { field: "captureColor"; title: qsTr("Capture color") }
                Label {
                    Layout.fillWidth: true
                    text: ControlMetrics.highContrast
                        ? qsTr("High contrast overrides icon colors. A dot marks each active icon.")
                        : qsTr("A dot marks activity. Select a bar icon for details.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                ShellButton {
                    objectName: "barPrivacyReset"
                    text: qsTr("Restore defaults")
                    enabled: root.editable && !root.same(root.draft, root.defaults)
                    onClicked: root.draft = Object.assign({}, root.defaults)
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: root.feedback
            visible: text.length > 0
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: ShellTheme.errorContainerForeground
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }
}
