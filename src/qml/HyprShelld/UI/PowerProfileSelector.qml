pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    objectName: "powerProfileSelector"
    required property var provider
    property bool explainUnavailable: false
    readonly property bool available: provider?.available === true
    visible: available || explainUnavailable
    spacing: 4

    function profileName(id: string): string {
        switch (id) {
        case "power-saver": return qsTr("Power Saver");
        case "balanced": return qsTr("Balanced");
        case "performance": return qsTr("Performance");
        default: return id;
        }
    }

    function statusText(): string {
        if (!available)
            return qsTr("Power profiles are unavailable on this computer.");
        if (provider.busy)
            return qsTr("Changing power profile…");
        if (!provider.profiles.includes("performance"))
            return "";
        const inhibited = provider.performanceInhibited;
        switch (inhibited || provider.performanceDegraded) {
        case "lap-detected":
            return inhibited ? qsTr("Performance mode is unavailable while the computer is on a lap.")
                : qsTr("Performance is limited while the computer is on a lap.");
        case "high-operating-temperature":
            return inhibited ? qsTr("Performance mode is unavailable while the computer is hot.")
                : qsTr("Performance is limited while the computer is hot.");
        default:
            return inhibited ? qsTr("Performance mode is temporarily unavailable.")
                : provider.performanceDegraded ? qsTr("Performance is temporarily limited.") : "";
        }
    }

    Label {
        Layout.fillWidth: true
        text: qsTr("Power profile")
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Flow {
        Layout.fillWidth: true
        visible: root.available
        spacing: 4
        Accessible.role: Accessible.Grouping
        Accessible.name: qsTr("Power profile")
        Repeater {
            model: root.available ? root.provider.profiles : []
            delegate: ShellRadioButton {
                required property string modelData
                objectName: "powerProfile_" + modelData
                text: root.profileName(modelData)
                font.family: ShellTheme.fontFamily
                autoExclusive: false
                checked: modelData === root.provider.activeProfile
                enabled: !root.provider.busy && (modelData !== "performance" || !root.provider.performanceInhibited)
                onClicked: {
                    // The daemon confirms the selection and can change it externally.
                    checked = Qt.binding(() => modelData === root.provider.activeProfile);
                    if (!checked)
                        root.provider.selectProfile(modelData);
                }
            }
        }
    }
    Label {
        objectName: "powerProfileStatus"
        Layout.fillWidth: true
        visible: text !== ""
        text: root.statusText()
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
    }
    Label {
        objectName: "powerProfileError"
        Layout.fillWidth: true
        visible: text !== ""
        text: root.provider?.errorText ?? ""
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        color: ShellTheme.error
        font.family: ShellTheme.fontFamily
        Accessible.role: Accessible.AlertMessage
    }
}
