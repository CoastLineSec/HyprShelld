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

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: ShellTheme.outline
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Caption {
            Layout.fillWidth: false
            text: qsTr("GPU")
            Accessible.role: Accessible.Heading
            font.pixelSize: 15
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
        }
        Caption {
            objectName: "gpuSensors"
            text: {
                const values = [];
                if (root.card?.temperature > 0)
                    values.push(qsTr("%1 °C").arg(root.card.temperature.toLocaleString(Qt.locale(), "f", 0)));
                if (root.card?.power >= 0)
                    values.push(qsTr("%1 W").arg(root.card.power.toLocaleString(Qt.locale(), "f", 1)));
                return values.join(" · ");
            }
        }
        Caption {
            objectName: "gpuUtilization"
            Layout.fillWidth: false
            font.pixelSize: 18
            font.weight: Font.DemiBold
            font.features: ({"tnum": 1})
            color: ShellTheme.onSurface
            text: root.trigger?.gpuText ?? ""
            Accessible.name: qsTr("GPU utilization %1").arg(text)
        }
    }
    ShellComboBox {
        id: picker
        objectName: "gpuPicker"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: root.cards.length > 1 || (!root.card && root.cards.length > 0)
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
        visible: !picker.visible || !root.card
        text: root.card?.name ?? (root.trigger?.gpuSelection !== "auto"
            ? qsTr("Selected GPU %1 is unavailable.").arg(root.trigger?.gpuSelection ?? "")
            : qsTr("No GPU detected."))
    }
    Caption {
        objectName: "gpuSource"
        visible: !!root.card && (!root.hasUsage || root.card.clientActivity)
        text: root.hasUsage ? qsTr("Busiest engine class · visible clients") : qsTr("Utilization unavailable")
    }
    PerformanceGraph {
        objectName: "gpuGraph"
        Layout.fillWidth: true
        Layout.preferredHeight: 58
        visible: root.hasUsage && root.graphs
        samples: visible ? (root.card?.samples ?? []) : []
        metric: "busy"
        accent: ShellTheme.primary
    }
    Caption {
        objectName: "gpuMemory"
        visible: root.card?.totalMiB > 0
        text: !visible ? "" : root.card.usedMiB >= 0
            ? qsTr("VRAM  %1 of %2").arg(root.capacity(root.card.usedMiB)).arg(root.capacity(root.card.totalMiB))
            : qsTr("VRAM capacity  %1").arg(root.capacity(root.card.totalMiB))
    }
}
