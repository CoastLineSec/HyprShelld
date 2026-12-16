pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsScrollView {
    id: root
    objectName: "authenticationPage"
    required property var readiness
    readonly property bool idle: readiness.active && !readiness.checking
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    function agentLabel(status: string): string {
        switch (status) {
        case "hyprland": return qsTr("hyprpolkitagent detected")
        case "other": return qsTr("Another agent detected")
        case "multiple": return qsTr("Multiple agents detected")
        case "configured": return qsTr("Another agent configured")
        case "missing": return qsTr("Service missing")
        case "masked": return qsTr("Service masked")
        case "failed": return qsTr("Service failed")
        case "inactive": return qsTr("No agent detected")
        default: return qsTr("Unverified")
        }
    }

    function agentHint(status: string): string {
        switch (status) {
        case "hyprland": return qsTr("Hyprland’s agent is running under your account.")
        case "other": return qsTr("HyprShelld leaves your existing agent in place.")
        case "multiple": return qsTr("Check your startup settings and choose one graphical agent to avoid conflicts.")
        case "configured": return qsTr("Check that your chosen agent has started, then refresh.")
        case "missing": return qsTr("Check that hyprpolkitagent is installed, or start your preferred agent.")
        case "masked": return qsTr("The Hyprland agent is blocked from starting. Check your preferred agent’s startup settings.")
        case "failed": return qsTr("Check the user journal for hyprpolkitagent.service and review your startup settings.")
        case "inactive": return qsTr("Check that your session starts a graphical authentication agent. A custom agent may go undetected.")
        default: return qsTr("Check your session and the HyprShelld installation, then refresh.")
        }
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurfaceMuted
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }

    component Check: ColumnLayout {
        id: row
        required property string label
        required property string value
        required property string hint
        required property bool positive
        Layout.fillWidth: true
        spacing: 6
        GridLayout {
            Layout.fillWidth: true
            columns: column.width < 460 ? 1 : 2
            Caption {
                text: row.label
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
            }
            Caption {
                objectName: row.objectName + "Value"
                text: !root.readiness.active ? qsTr("Paused")
                    : root.readiness.checking ? qsTr("Checking…") : row.value
                color: root.idle && row.positive ? ShellTheme.success : ShellTheme.onSurfaceMuted
                horizontalAlignment: column.width < 460 ? Text.AlignLeft : Text.AlignRight
                font.weight: Font.Medium
            }
        }
        Caption {
            objectName: row.objectName + "Hint"
            visible: root.idle
            text: root.idle ? row.hint : ""
        }
    }

    ColumnLayout {
        id: column
        width: Math.max(0, Math.min(root.availableWidth, 820) - 2 * SettingsMetrics.pageInset)
        x: (root.availableWidth - width) / 2
        spacing: SettingsMetrics.sectionGap

        GridLayout {
            Layout.fillWidth: true
            Layout.topMargin: SettingsMetrics.pageTop
            columns: column.width < 420 ? 1 : 2
            Caption {
                text: qsTr("Authentication")
                color: ShellTheme.onBackground
                font.pixelSize: SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
                Accessible.role: Accessible.Heading
            }
            ShellButton {
                objectName: "refreshAuthentication"
                text: qsTr("Refresh")
                enabled: root.idle
                onClicked: root.readiness.refresh()
            }
        }
        Caption {
            text: qsTr("Polkit checks whether an app may make a system change. A graphical agent can ask you to authenticate when approval is required.")
        }
        Pane {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            padding: SettingsMetrics.sectionPadding
            background: SettingsSectionBackground {}
            contentItem: ColumnLayout {
                spacing: 20
                Check {
                    objectName: "polkitAuthority"
                    label: qsTr("Polkit service")
                    positive: root.readiness.authority === "available"
                    value: positive ? qsTr("Responding")
                        : root.readiness.authority === "inactive" ? qsTr("Inactive") : qsTr("Unverified")
                    hint: positive ? qsTr("The system authorization service responded.")
                        : root.readiness.authority === "inactive"
                            ? qsTr("Polkit can start on demand. If prompts fail, check that polkit is installed.")
                            : qsTr("Check the system bus and polkit.service, then refresh.")
                }
                Check {
                    objectName: "authenticationAgent"
                    label: qsTr("Graphical agent")
                    positive: root.readiness.agent === "hyprland" || root.readiness.agent === "other"
                    value: root.agentLabel(root.readiness.agent)
                    hint: root.agentHint(root.readiness.agent)
                }
                Check {
                    objectName: "authenticationHelper"
                    label: qsTr("Authentication helper")
                    positive: root.readiness.helper === "socket" || root.readiness.helper === "legacy"
                    value: root.readiness.helper === "socket" ? qsTr("Socket detected")
                        : root.readiness.helper === "legacy" ? qsTr("Executable detected")
                        : root.readiness.helper === "missing" ? qsTr("Not detected") : qsTr("Unverified")
                    hint: positive ? qsTr("The helper lets Polkit verify credentials outside the shell.")
                        : qsTr("Check polkit-agent-helper.socket and the polkit installation. Prompts may fail even with a running agent.")
                }
            }
        }
        Caption {
            Layout.bottomMargin: 24
            text: qsTr("Detection covers your account across sessions. These checks never ask for a password. Only an actual authorization request can confirm that the agent works in this session.")
        }
    }
}
