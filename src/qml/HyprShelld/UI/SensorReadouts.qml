pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property SystemMonitorButton trigger
    required property bool graphs
    readonly property var preferences: trigger?.displaySettings ?? {}
    readonly property var report: visible ? trigger?.monitor?.sensors ?? null : null
    readonly property var overrides: {
        try {
            return JSON.parse(preferences.sensorOverrides || "{}");
        } catch (_) {
            return {};
        }
    }
    readonly property var channels: {
        const rows = [];
        const high = Number(preferences.sensorTemperature);
        const low = Number(preferences.sensorFanMinimum);
        for (const channel of report?.channels ?? []) {
            const custom = channel.stable ? overrides?.[channel.id] : null;
            if (custom?.hidden)
                continue;
            const fan = channel.kind === "fan";
            const warning = !custom?.muted && (fan ? channel.value < low : channel.value >= high);
            rows.push({channel, fan, warning, name: custom?.name || channel.label,
                text: root.format(channel.value, fan)});
        }
        return rows;
    }
    readonly property var warnings: channels.filter(r => r.warning)
    property string selected: ""
    onChannelsChanged: if (selected && !channels.some(r => r.channel.id === selected)) selected = ""
    onVisibleChanged: if (!visible) toggle.checked = false
    onGraphsChanged: if (!graphs) selected = ""
    objectName: "sensorReadouts"
    spacing: 4

    function format(value: real, fan: bool): string {
        const digits = fan || Number.isInteger(value) ? 0 : 1;
        return (fan ? qsTr("%1 RPM") : qsTr("%1 °C")).arg(value.toLocaleString(Qt.locale(), "f", digits));
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
        font.pixelSize: 12
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }

    ShellButton {
        id: toggle
        objectName: "sensorToggle"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: 32
        checkable: true
        text: (root.channels.length ? qsTr("Hardware sensors (%1)").arg(root.channels.length)
            : qsTr("Hardware sensors")) + (checked ? "  ▴" : "  ▾")
        Accessible.name: qsTr("Hardware sensors")
        Accessible.description: checked ? qsTr("Collapse sensor readings") : qsTr("Expand sensor readings")
        onCheckedChanged: if (!checked) root.selected = ""
    }
    Caption {
        objectName: "sensorAlert"
        visible: root.warnings.length > 0 && !toggle.checked
        text: {
            const messages = [];
            for (const fan of [false, true]) {
                const group = root.warnings.filter(r => r.fan === fan);
                if (!group.length)
                    continue;
                const first = group[0];
                messages.push((fan ? qsTr("Low fan speed") : qsTr("High temperature")) + " · "
                    + first.name + " · " + first.text + (group.length > 1 ? qsTr(" (+%1)").arg(group.length - 1) : ""));
            }
            return messages.join("\n");
        }
        padding: 6
        color: ShellTheme.warningContainerForeground
        font.weight: Font.DemiBold
        background: Rectangle {
            radius: ControlMetrics.radius(12)
            color: ShellTheme.warningContainer
            border.color: ShellTheme.warningOutline
        }
    }
    Caption {
        objectName: "sensorStatus"
        visible: toggle.checked && !root.channels.length
        text: !root.report || root.report.status === "waiting" ? qsTr("Checking hardware sensors…")
            : root.report.status === "unsupported" ? qsTr("Update hyprhwmon to view hardware sensors.")
            : root.report.status === "unavailable" ? qsTr("Hardware sensors unavailable.")
            : root.report.channels?.length ? qsTr("All sensors are hidden in Settings.")
            : qsTr("No supported temperature or fan readings.")
    }
    Repeater {
        model: toggle.checked ? root.channels.length : 0
        delegate: ColumnLayout {
            id: row
            required property int index
            readonly property var item: root.channels[index] ?? null
            readonly property var channel: item?.channel ?? null
            readonly property bool fan: item?.fan ?? false
            readonly property bool warning: item?.warning ?? false
            readonly property bool expanded: root.graphs && root.selected === channel?.id
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 3
            Caption {
                visible: row.index === 0 || row.fan !== root.channels[row.index - 1]?.fan
                text: row.fan ? qsTr("Fans and pumps") : qsTr("Temperatures")
                font.weight: Font.DemiBold
                topPadding: 4
                Accessible.role: Accessible.Heading
            }
            AbstractButton {
                id: button
                objectName: "sensorRow" + row.index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: Math.max(40, implicitContentHeight + 8)
                hoverEnabled: root.graphs
                enabled: root.graphs
                horizontalPadding: 8
                verticalPadding: 4
                text: (row.item?.name ?? "") + " · " + (row.channel?.chip ?? "") + " · " + (row.item?.text ?? "")
                Accessible.name: text
                Accessible.description: status.text
                Accessible.checkable: root.graphs
                Accessible.checked: row.expanded
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
                onClicked: root.selected = row.expanded ? "" : row.channel.id
                background: Rectangle {
                    radius: ControlMetrics.radius(12)
                    color: row.warning ? ShellTheme.warningContainer : button.down ? ShellTheme.surfacePressed
                        : button.hovered || row.expanded ? ShellTheme.surfaceHover : "transparent"
                    border.color: button.visualFocus ? ShellTheme.primary : ShellTheme.warningOutline
                    border.width: button.visualFocus || row.warning ? 1 : 0
                }
                contentItem: RowLayout {
                    spacing: 6
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 0
                        Caption {
                            objectName: "sensorName" + row.index
                            text: row.item?.name ?? ""
                            color: row.warning ? ShellTheme.warningContainerForeground : ShellTheme.onSurface
                            font.weight: Font.DemiBold
                        }
                        Caption {
                            id: status
                            objectName: "sensorSource" + row.index
                            font.pixelSize: 11
                            color: row.warning ? ShellTheme.warningContainerForeground : ShellTheme.onSurfaceMuted
                            text: (row.channel?.chip ?? "") + (row.warning
                                ? " · " + (row.fan ? qsTr("Low fan speed") : qsTr("High temperature")) : "")
                        }
                    }
                    Caption {
                        objectName: "sensorValue" + row.index
                        Layout.fillWidth: false
                        Layout.minimumWidth: implicitWidth
                        text: row.item?.text ?? ""
                        color: row.warning ? ShellTheme.warningContainerForeground : ShellTheme.onSurface
                        font.pixelSize: 14
                        font.features: ({"tnum": 1})
                    }
                    Caption {
                        visible: root.graphs
                        Layout.fillWidth: false
                        text: row.expanded ? "▴" : "▾"
                        color: row.warning ? ShellTheme.warningContainerForeground : ShellTheme.onSurfaceMuted
                    }
                }
            }
            Loader {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                active: row.expanded
                visible: active
                sourceComponent: ColumnLayout {
                    id: details
                    readonly property var history: row.channel?.samples ?? []
                    readonly property real peak: history.reduce((v, point) => Math.max(v, point.value), row.channel?.value ?? 0)
                    readonly property real low: history.reduce((v, point) => Math.min(v, point.value), row.channel?.value ?? 0)
                    spacing: 2
                    PerformanceGraph {
                        objectName: "sensorGraph"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredHeight: 60
                        samples: details.history
                        metric: "value"
                        accent: row.fan ? ShellTheme.companion : ShellTheme.primary
                        minimum: Math.min(0, Math.floor(details.low / 10) * 10)
                        maximum: row.fan ? Math.max(500, Math.ceil(details.peak / 500) * 500)
                            : Math.max(100, Math.ceil(details.peak / 10) * 10)
                    }
                    Caption {
                        objectName: "sensorRange"
                        text: qsTr("Last minute · Low %1 · Peak %2")
                            .arg(root.format(details.low, row.fan)).arg(root.format(details.peak, row.fan))
                    }
                }
            }
        }
    }
}
