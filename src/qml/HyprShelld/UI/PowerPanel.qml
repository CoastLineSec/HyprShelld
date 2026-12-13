pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root
    objectName: "powerPanel"
    required property var actions
    required property var powerProfiles
    required property var backlight
    property var battery: null
    property var displaySettings: PowerWidgetSettings.defaults
    property string pending: ""
    signal settingsRequested()
    signal dismissRequested()
    focus: true
    implicitHeight: Math.ceil(body.implicitHeight + 2 * viewport.anchors.margins)
    readonly property int batterySummaryHeight: summary.visible ? Math.ceil(summary.implicitHeight + body.spacing) : 0
    readonly property int profileSelectorHeight: profiles.visible ? Math.ceil(profiles.implicitHeight + body.spacing) : 0
    readonly property int brightnessHeight: brightness.visible ? Math.ceil(brightness.implicitHeight + body.spacing) : 0

    readonly property bool hibernateVisible: displaySettings.showHibernate && actions.hibernateSupported
    onHibernateVisibleChanged: {
        if (!hibernateVisible && pending === "hibernate")
            pending = "";
    }

    readonly property var choices: [
        { id: "lock", label: qsTr("Lock"), visible: displaySettings.showLock },
        { id: "suspend", label: qsTr("Suspend"), visible: displaySettings.showSuspend,
          question: qsTr("Put this computer to sleep?") },
        { id: "hibernate", label: qsTr("Hibernate"), visible: hibernateVisible,
          question: qsTr("Save your session to disk and hibernate?") },
        { id: "logout", label: qsTr("Log out"), visible: displaySettings.showLogout,
          question: qsTr("Close your apps and log out?") },
        { id: "reboot", label: qsTr("Restart"), visible: displaySettings.showReboot,
          question: qsTr("Close your apps and restart the computer?") },
        { id: "poweroff", label: qsTr("Shut down"), visible: displaySettings.showPowerOff,
          question: qsTr("Close your apps and shut down the computer?") }
    ]
    readonly property var selected: choices.find(choice => choice.visible && choice.id === pending)
    readonly property bool confirming: !!selected
    onConfirmingChanged: { if (confirming) cancel.forceActiveFocus(Qt.TabFocusReason); }
    onEnabledChanged: { if (!enabled) pending = ""; }
    onDisplaySettingsChanged: pending = ""

    function reason(id: string): string {
        return actions.unavailableReasons[id] ?? qsTr("Checking availability…")
    }

    function choose(id: string): void {
        if (!enabled || actions.busy || reason(id) !== "" || !choices.some(choice => choice.visible && choice.id === id))
            return;
        if (id !== "lock" && displaySettings.confirmActions && pending !== id)
            pending = id;
        else
            actions.request(id);
    }

    Connections {
        target: root.actions
        function onFinished(action, accepted) {
            root.pending = "";
            if (accepted && root.enabled)
                root.dismissRequested();
        }
    }

    ScrollView {
        id: viewport
        objectName: "powerViewport"
        anchors.fill: parent
        anchors.margins: 14
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            id: body
            width: viewport.availableWidth
            spacing: 6
            Label {
                Layout.fillWidth: true
                text: root.confirming ? root.selected.question : qsTr("Power")
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: ShellTheme.onSurface
                font.family: ShellTheme.fontFamily
                font.pixelSize: 19
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            RowLayout {
                id: summary
                objectName: "powerBatterySummary"
                Layout.fillWidth: true
                visible: gauge.present && !root.confirming
                spacing: 9
                Accessible.role: Accessible.StaticText
                Accessible.name: gauge.description
                PowerBatteryIndicator {
                    id: gauge
                    battery: root.battery
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label {
                        Layout.fillWidth: true
                        text: gauge.deviceName
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurface
                        font.family: ShellTheme.fontFamily
                        font.weight: Font.DemiBold
                        Accessible.ignored: true
                    }
                    Label {
                        objectName: "powerBatteryState"
                        Layout.fillWidth: true
                        text: gauge.detail
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurfaceMuted
                        font.family: ShellTheme.fontFamily
                        font.pixelSize: 12
                        Accessible.ignored: true
                    }
                }
                Label {
                    objectName: "powerBatteryPercentage"
                    visible: text !== ""
                    text: gauge.levelText
                    color: ShellTheme.onSurface
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    Accessible.ignored: true
                }
            }
            BrightnessControl {
                id: brightness
                Layout.fillWidth: true
                provider: root.backlight
                visible: available && !root.confirming
            }
            PowerProfileSelector {
                id: profiles
                Layout.fillWidth: true
                provider: root.powerProfiles
                visible: available && !root.confirming
            }
            ColumnLayout {
                visible: !root.confirming
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: root.choices
                    delegate: ColumnLayout {
                        id: row
                        required property var modelData
                        readonly property string reason: root.reason(modelData.id)
                        Layout.fillWidth: true
                        spacing: 2
                        visible: modelData.visible
                        ShellButton {
                            Layout.fillWidth: true
                            objectName: "powerAction-" + row.modelData.id
                            text: row.modelData.label
                            enabled: row.reason === "" && !root.actions.busy
                            Accessible.description: row.reason
                            onClicked: root.choose(row.modelData.id)
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: row.reason !== ""
                            text: row.reason
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                            color: ShellTheme.onSurfaceMuted
                            font.family: ShellTheme.fontFamily
                            font.pixelSize: 12
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: !root.choices.some(choice => choice.visible)
                    text: qsTr("Choose actions in Power settings.")
                    wrapMode: Text.WordWrap
                    color: ShellTheme.onSurfaceMuted
                }
            }

            Label {
                objectName: "powerActionMessage"
                Layout.fillWidth: true
                visible: text !== ""
                text: root.confirming ? root.reason(root.pending) : root.actions.errorText
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: ShellTheme.onSurface
                font.family: ShellTheme.fontFamily
            }

            RowLayout {
                Layout.fillWidth: true
                visible: root.confirming
                ShellButton {
                    id: cancel
                    objectName: "powerCancel"
                    Layout.fillWidth: true
                    text: qsTr("Cancel")
                    enabled: !root.actions.busy
                    onClicked: root.pending = ""
                }
                ShellButton {
                    objectName: "powerConfirm"
                    Layout.fillWidth: true
                    text: root.selected?.label ?? ""
                    enabled: root.confirming && !root.actions.busy && root.reason(root.pending) === ""
                    onClicked: root.choose(root.pending)
                }
            }
            ShellButton {
                Layout.fillWidth: true
                visible: !root.confirming
                text: qsTr("Power settings")
                onClicked: root.settingsRequested()
            }
        }
    }
}
