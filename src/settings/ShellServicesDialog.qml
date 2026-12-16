pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsDialog {
    id: root

    objectName: "desktopServicesDialog"
    required property var services
    required property bool controlsAvailable
    required property bool busy
    required property string controllingUnit
    required property string statusText
    property string errorUnit: ""
    property string errorMessage: ""

    signal controlRequested(string unitName, string action)

    title: qsTr("Desktop services")
    modal: true
    standardButtons: Dialog.Close
    anchors.centerIn: parent
    width: Math.min(560, Math.max(0, parent ? parent.width - 32 : 0))
    height: Math.min(500, Math.max(0, parent ? parent.height - 32 : 0))

    function labelForState(state) {
        switch (state) {
        case "active": return qsTr("Running");
        case "inactive": return qsTr("Stopped");
        case "activating": return qsTr("Starting");
        case "deactivating": return qsTr("Stopping");
        case "reloading":
        case "refreshing": return qsTr("Reloading");
        case "failed": return qsTr("Failed");
        case "maintenance": return qsTr("Maintenance");
        case "not-found": return qsTr("Unavailable");
        default: return qsTr("Unknown");
        }
    }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: root.statusText
            wrapMode: Text.Wrap
        }

        Label {
            Layout.fillWidth: true
            visible: !root.controlsAvailable
            text: qsTr("Service controls are unavailable while the shell is stopped or its health service is unavailable.")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }

        SettingsScrollView {
            id: servicesScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            ColumnLayout {
                width: servicesScroll.availableWidth
                spacing: 8

                Repeater {
                    model: root.services

                    delegate: RowLayout {
                        id: serviceRow
                        required property var modelData
                        readonly property bool running: modelData.state === "active"
                        readonly property bool canStart: modelData.startAllowed !== false
                            && (modelData.state === "inactive" || modelData.state === "failed")
                        Layout.fillWidth: true
                        spacing: 8

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                Layout.fillWidth: true
                                text: serviceRow.modelData.name
                                font.weight: Font.DemiBold
                                wrapMode: Text.Wrap
                            }

                            Label {
                                objectName: "desktopServiceState-" + serviceRow.modelData.unit
                                Layout.fillWidth: true
                                text: root.controllingUnit === serviceRow.modelData.unit
                                    ? qsTr("Applying change…") : root.labelForState(serviceRow.modelData.state)
                                color: serviceRow.modelData.state === "failed"
                                    ? ShellTheme.error : ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                            }
                        }

                        ShellButton {
                            objectName: "desktopServiceStartStop-" + serviceRow.modelData.unit
                            visible: root.controlsAvailable && (serviceRow.running || serviceRow.canStart)
                            enabled: !root.busy
                            text: serviceRow.running ? qsTr("Stop") : qsTr("Start")
                            Accessible.name: serviceRow.running
                                ? qsTr("Stop %1").arg(serviceRow.modelData.name)
                                : qsTr("Start %1").arg(serviceRow.modelData.name)
                            onClicked: root.controlRequested(serviceRow.modelData.unit,
                                serviceRow.running ? "stop" : "start")
                        }

                        ShellButton {
                            objectName: "desktopServiceRestart-" + serviceRow.modelData.unit
                            visible: root.controlsAvailable && serviceRow.running
                            enabled: !root.busy && serviceRow.modelData.startAllowed !== false
                            text: qsTr("Restart")
                            Accessible.name: qsTr("Restart %1").arg(serviceRow.modelData.name)
                            onClicked: root.controlRequested(serviceRow.modelData.unit, "restart")
                        }
                    }
                }
            }
        }

        Label {
            objectName: "desktopServiceControlError"
            Layout.fillWidth: true
            visible: root.errorMessage.length > 0
            text: {
                const service = root.services.find(row => row.unit === root.errorUnit);
                return service ? qsTr("%1. %2").arg(service.name).arg(root.errorMessage)
                    : root.errorMessage;
            }
            color: ShellTheme.error
            wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
        }
    }
}
