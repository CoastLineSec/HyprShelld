pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property SystemMonitorButton trigger
    required property bool graphs
    readonly property var card: trigger?.gpu ?? null
    readonly property var cards: trigger?.cards ?? []
    readonly property bool hasUsage: !!card && card.busy >= 0
    // Keep an open device picker stable across telemetry updates.
    readonly property string inventory: JSON.stringify(cards.map(g => ({id: g.id, name: g.name})))
    readonly property var devices: JSON.parse(inventory)
    objectName: "gpuReadouts"
    spacing: 5

    function capacity(mib: real): string {
        return mib >= 1024 ? qsTr("%1 GiB").arg((mib / 1024).toLocaleString(Qt.locale(), "f", 1))
                           : qsTr("%1 MiB").arg(mib.toLocaleString(Qt.locale(), "f", 0));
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

    MonitorSectionHeader {
        id: header
        objectName: "gpuToggle"
        trigger: root.trigger
        section: "gpu"
        text: qsTr("GPU")
        detailName: "gpuSensors"
        detail: {
            const values = [];
            if (root.card?.temperature > 0)
                values.push(qsTr("%1 °C").arg(root.card.temperature.toLocaleString(Qt.locale(), "f", 0)));
            if (root.card?.power >= 0)
                values.push(qsTr("%1 W").arg(root.card.power.toLocaleString(Qt.locale(), "f", 1)));
            return values.join(" · ");
        }
        valueName: "gpuUtilization"
        value: root.trigger?.gpuText ?? ""
    }
    ShellComboBox {
        id: picker
        objectName: "gpuPicker"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: header.checked && (root.cards.length > 1 || (!root.card && root.cards.length > 0))
        Accessible.name: qsTr("GPU for this panel")
        textRole: "label"
        valueRole: "id"
        model: root.devices.map(g => ({id: g.id, label: g.id + " · " + g.name}))
        currentIndex: root.devices.findIndex(g => g.id === root.card?.id)
        displayText: currentIndex >= 0 ? currentText : qsTr("Choose a GPU")
        onActivated: index => root.trigger.gpuOverride = root.devices[index].id
    }
    Caption {
        objectName: "gpuName"
        visible: header.checked && (!picker.visible || !root.card)
        text: root.card?.name ?? (root.trigger?.gpuSelection !== "auto"
            ? qsTr("Selected GPU %1 is unavailable.").arg(root.trigger?.gpuSelection ?? "")
            : qsTr("No GPU detected."))
    }
    Caption {
        objectName: "gpuSource"
        visible: header.checked && !!root.card && (!root.hasUsage || root.card.clientActivity)
        text: root.hasUsage ? qsTr("Busiest engine class · visible clients") : qsTr("Utilization unavailable")
    }
    PerformanceGraph {
        objectName: "gpuGraph"
        Layout.fillWidth: true
        Layout.preferredHeight: 58
        visible: header.checked && root.hasUsage && root.graphs
        samples: visible ? (root.card?.samples ?? []) : []
        metric: "busy"
        accent: ShellTheme.primary
    }
    Caption {
        objectName: "gpuMemory"
        visible: header.checked && root.card?.totalMiB > 0
        text: !visible ? "" : root.card.usedMiB >= 0
            ? qsTr("VRAM  %1 of %2").arg(root.capacity(root.card.usedMiB)).arg(root.capacity(root.card.totalMiB))
            : qsTr("VRAM capacity  %1").arg(root.capacity(root.card.totalMiB))
    }
}
