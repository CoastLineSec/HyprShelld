pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root
    objectName: "systemMonitorPanel"
    required property SystemMonitorButton trigger
    readonly property bool available: !!trigger?.available
    readonly property bool graphs: available && trigger.displaySettings.showGraphs !== false
    readonly property var samples: graphs ? (trigger.reading.samples ?? []) : []
    focus: true
    implicitWidth: 348
    implicitHeight: body.implicitHeight + 28

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        wrapMode: Text.Wrap
    }
    component Meter: ColumnLayout {
        id: meter
        required property string metric
        required property string title
        required property string usage
        property string detail: ""
        required property color accent
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Caption {
                Layout.fillWidth: false
                font.pixelSize: 15
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
                text: meter.title
            }
            Caption {
                text: meter.detail
                font.pixelSize: 12
            }
            Caption {
                Layout.fillWidth: false
                font.pixelSize: 18
                font.weight: Font.DemiBold
                font.features: ({"tnum": 1})
                color: ShellTheme.onSurface
                text: meter.usage
            }
        }
        PerformanceGraph {
            objectName: meter.metric + "Graph"
            Layout.fillWidth: true
            visible: root.graphs
            samples: root.samples
            metric: meter.metric
            accent: meter.accent
        }
    }

    ScrollView {
        id: scroll
        objectName: "monitorScroll"
        anchors.fill: parent
        anchors.margins: 14
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: body
            width: scroll.availableWidth
            spacing: 12
            Caption {
                text: qsTr("System Monitor")
                Accessible.role: Accessible.Heading
                font.pixelSize: 17
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
            }
            Caption {
                objectName: "monitorStatus"
                visible: !root.available
                text: root.available ? "" : (root.trigger?.summary ?? "")
            }
            Caption {
                visible: !root.available
                text: qsTr("Install and start the optional hyprhwmon user service to see live readings.")
            }
            Meter {
                visible: root.available
                metric: "cpu"
                title: qsTr("CPU")
                usage: root.trigger?.cpuText ?? ""
                detail: root.trigger?.cpuDetails || (root.trigger?.reading?.cpuPercent < 0 ? qsTr("Measuring…") : "")
                accent: ShellTheme.primary
            }
            LogicalCpuGrid {
                Layout.fillWidth: true
                trigger: root.trigger
                graphs: root.graphs
            }
            Meter {
                visible: root.available
                metric: "memory"
                title: qsTr("Memory")
                usage: root.trigger?.memoryText ?? ""
                detail: qsTr("%1 of %2").arg(root.trigger?.used ?? "").arg(root.trigger?.total ?? "")
                accent: ShellTheme.companion
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.graphs
                Caption { text: qsTr("1 min ago") }
                Caption { text: qsTr("0–100%"); horizontalAlignment: Text.AlignHCenter }
                Caption { text: qsTr("Now"); horizontalAlignment: Text.AlignRight }
            }
            MemoryDetails {
                Layout.fillWidth: true
                details: root.available && root.trigger.displaySettings.showMemoryDetails !== false
                    ? root.trigger.reading.memoryDetails ?? null : null
            }
            StorageReadouts {
                Layout.fillWidth: true
                visible: root.available && root.trigger.displaySettings.showStorage === true
                trigger: root.trigger
                graphs: root.graphs
            }
            SensorReadouts {
                Layout.fillWidth: true
                visible: root.available && root.trigger.displaySettings.showSensors === true
                trigger: root.trigger
                graphs: root.graphs
            }
            GpuReadouts {
                Layout.fillWidth: true
                visible: root.available && root.trigger.displaySettings.showGpu === true
                    && (root.trigger.cards.length > 0 || root.trigger.gpuSelection !== "auto" || root.trigger.showGpu)
                trigger: root.trigger
                graphs: root.graphs
            }
            VirtualMachineReadouts {
                Layout.fillWidth: true
                visible: root.available && root.trigger.displaySettings.showVirtualMachines === true
                trigger: root.trigger
            }
            TopApplications {
                // Keep the list and confirmation in view while the section
                // grows. Leave the viewport alone if the user scrolled away.
                function reveal(): void {
                    const view = scroll.contentItem as Flickable;
                    if (!expanded || !view || view.moving || y < view.contentY || y >= view.contentY + view.height)
                        return;
                    const bottom = y + height - view.height;
                    if (bottom > view.contentY)
                        view.contentY = Math.min(y, bottom);
                }
                onHeightChanged: if (expanded) Qt.callLater(reveal)

                Layout.fillWidth: true
                visible: root.available && root.trigger.displaySettings.showApplications === true
                trigger: root.trigger
            }
        }
    }
}
