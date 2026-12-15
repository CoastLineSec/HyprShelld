pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var report
    required property var names
    required property var preferences
    required property real now
    required property bool showDetails
    readonly property string status: report?.status ?? "waiting"
    readonly property real threshold: preferences.driveTemperature === "off" ? 0
        : Number(preferences.driveTemperature ?? "70")
    spacing: 6

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: text.length > 0
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
        font.pixelSize: 12
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    ShellButton {
        id: toggle
        objectName: "healthToggle"
        visible: root.showDetails
        onVisibleChanged: if (!visible) checked = false
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: 32
        checkable: true
        text: qsTr("Drive health") + (checked ? "  ▴" : "  ▾")
        Accessible.name: qsTr("Drive health")
        Accessible.description: checked ? qsTr("Collapse drive health") : qsTr("Expand drive health")
    }
    Caption {
        objectName: "healthStatus"
        visible: toggle.checked && text.length > 0
        text: root.status === "waiting" ? qsTr("Checking cached drive health…")
            : root.status === "unsupported" ? qsTr("Update hyprhwmon to view cached drive health.")
            : root.status === "unavailable" ? qsTr("Cached drive health unavailable.") : ""
    }
    Repeater {
        model: root.visible && root.status === "available" ? root.names.length : 0
        delegate: ColumnLayout {
            id: row
            required property int index
            readonly property string name: root.names[index] ?? ""
            readonly property var dataRow: root.report?.drives?.[name] ?? {}
            readonly property real minutes: Math.floor((root.now / 1000 - (dataRow.updatedUnix ?? 0)) / 60)
            readonly property bool stale: minutes >= 60 || minutes < 0
            readonly property bool failure: dataRow.healthy === false || dataRow.critical === true
            readonly property string warning: {
                if (root.preferences.driveWarnings === false || !dataRow.updatedUnix)
                    return "";
                const flags = [];
                if (failure)
                    flags.push(qsTr("SMART warning"));
                if (dataRow.badSectors > 0)
                    flags.push(qsTr("Bad sectors"));
                if (dataRow.mediaErrors > 0)
                    flags.push(qsTr("Media errors"));
                if (dataRow.wearPercent >= 100)
                    flags.push(qsTr("Rated endurance reached"));
                if (!stale && root.threshold > 0 && dataRow.tempC >= root.threshold)
                    flags.push(qsTr("High temperature"));
                return flags.join(" · ");
            }
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: toggle.checked || warning.length > 0
            spacing: 3

            Caption {
                objectName: "healthAlert" + row.index
                text: row.warning ? (row.stale ? qsTr("%1 · Last report · %2") : qsTr("%1 · %2"))
                    .arg(row.name).arg(row.warning) : ""
                padding: 6
                color: ShellTheme.warningContainerForeground
                font.weight: Font.DemiBold
                background: Rectangle {
                    radius: ControlMetrics.radius(12)
                    color: ShellTheme.warningContainer
                    border.color: ShellTheme.warningOutline
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                visible: toggle.checked
                spacing: 3
                Caption {
                    objectName: "healthSummary" + row.index
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    text: row.name + " · " + (row.dataRow.unsupported ? qsTr("Health unsupported")
                        : !row.dataRow.updatedUnix ? qsTr("No cached health data")
                        : row.stale ? (row.failure ? qsTr("Last report · SMART warning") : qsTr("Last report"))
                        : row.failure ? qsTr("SMART warning")
                        : row.dataRow.healthy === true ? qsTr("No SMART warnings") : qsTr("Health unknown"))
                }
                Caption {
                    objectName: "healthStats" + row.index
                    text: {
                        const fields = [];
                        if (row.dataRow.tempC !== undefined)
                            fields.push(qsTr("%1 °C").arg(row.dataRow.tempC.toLocaleString(Qt.locale(), "f", 0)));
                        if (row.dataRow.powerOnHours !== undefined)
                            fields.push(qsTr("%1 h powered on").arg(row.dataRow.powerOnHours.toLocaleString(Qt.locale(), "f", 0)));
                        return fields.join(" · ");
                    }
                }
                Caption {
                    objectName: "healthWear" + row.index
                    text: row.dataRow.wearPercent === undefined ? ""
                        : qsTr("%1% used · %2% estimated endurance left").arg(row.dataRow.wearPercent)
                            .arg(Math.max(0, 100 - row.dataRow.wearPercent))
                }
                Caption {
                    objectName: "healthErrors" + row.index
                    text: {
                        const counts = [];
                        if (row.dataRow.mediaErrors !== undefined)
                            counts.push(qsTr("Media errors · %1").arg(row.dataRow.mediaErrors));
                        if (row.dataRow.badSectors !== undefined)
                            counts.push(qsTr("Bad sectors · %1").arg(row.dataRow.badSectors));
                        return counts.join("    ");
                    }
                }
                Caption {
                    objectName: "healthAge" + row.index
                    text: !row.dataRow.updatedUnix ? ""
                        : row.minutes < 0 ? qsTr("Update time unknown")
                        : row.minutes === 0 ? qsTr("Updated less than a minute ago")
                        : row.minutes < 60 ? qsTr("Updated %1 min ago").arg(row.minutes)
                        : row.minutes < 1440 ? qsTr("Updated %1 h ago").arg(Math.floor(row.minutes / 60))
                        : qsTr("Updated %1 d ago").arg(Math.floor(row.minutes / 1440))
                }
            }
        }
    }
}
