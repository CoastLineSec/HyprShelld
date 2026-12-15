pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root
    objectName: "systemMonitorPanel"
    required property SystemMonitorButton trigger
    readonly property bool available: !!trigger?.available
    readonly property var settings: trigger?.displaySettings ?? SystemMonitorWidgetSettings.defaults
    readonly property bool graphs: available && settings.showGraphs !== false
    readonly property var samples: graphs ? (trigger.reading.samples ?? []) : []
    readonly property string sectionOrder: settings.sectionOrder ?? SystemMonitorWidgetSettings.defaults.sectionOrder
    readonly property var sections: ({cpu, memory, storage, sensors, gpu, virtualMachines, applications})
    readonly property bool noOtherSections: !settings.showCpu && !settings.showMemory && !settings.showStorage
        && !settings.showSensors && !settings.showApplications && !settings.showVirtualMachines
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
        required property string detail
        required property color accent
        spacing: 4
        MonitorSectionHeader {
            id: header
            objectName: meter.metric === "cpu" ? "cpuToggle" : "memorySectionToggle"
            trigger: root.trigger
            section: meter.metric
            text: meter.title
            detail: meter.detail
            value: meter.usage
        }
        PerformanceGraph {
            objectName: meter.metric + "Graph"
            Layout.fillWidth: true
            visible: header.checked && root.graphs
            samples: visible ? root.samples : []
            metric: meter.metric
            accent: meter.accent
        }
        RowLayout {
            Layout.fillWidth: true
            visible: header.checked && root.graphs
            Caption { text: qsTr("1 min ago") }
            Caption { text: qsTr("0–100%"); horizontalAlignment: Text.AlignHCenter }
            Caption { text: qsTr("Now"); horizontalAlignment: Text.AlignRight }
        }
    }

    Component {
        id: cpu
        Meter {
            metric: "cpu"
            title: qsTr("CPU")
            usage: root.trigger?.cpuText ?? ""
            detail: root.trigger?.cpuDetails || (root.trigger?.reading?.cpuPercent < 0 ? qsTr("Measuring…") : "")
            accent: ShellTheme.primary
            LogicalCpuGrid {
                Layout.fillWidth: true
                trigger: root.trigger
                graphs: root.graphs
            }
        }
    }
    Component {
        id: memory
        Meter {
            metric: "memory"
            title: qsTr("Memory")
            usage: root.trigger?.memoryText ?? ""
            detail: qsTr("%1 of %2").arg(root.trigger?.used ?? "").arg(root.trigger?.total ?? "")
            accent: ShellTheme.companion
            MemoryDetails {
                Layout.fillWidth: true
                details: root.available && root.settings.showMemoryDetails !== false && root.trigger?.sectionExpanded("memory")
                    ? root.trigger?.reading?.memoryDetails ?? null : null
            }
        }
    }
    Component {
        id: storage
        StorageReadouts { trigger: root.trigger; graphs: root.graphs }
    }
    Component {
        id: sensors
        SensorReadouts { trigger: root.trigger; graphs: root.graphs }
    }
    Component {
        id: gpu
        GpuReadouts { trigger: root.trigger; graphs: root.graphs }
    }
    Component {
        id: virtualMachines
        VirtualMachineReadouts { trigger: root.trigger }
    }
    Component {
        id: applications
        TopApplications {
            trigger: root.trigger
            // Avoid scrolling past the user's first section on initial samples.
            property bool interacted: false
            onPendingChanged: if (pending) interacted = true
            function reveal(): void {
                const view = scroll.contentItem as Flickable;
                const top = mapToItem(body, 0, 0).y;
                if (!expanded || !view || view.moving || top < view.contentY || top >= view.contentY + view.height)
                    return;
                const bottom = top + height - view.height;
                if (bottom > view.contentY)
                    view.contentY = Math.min(top, bottom);
            }
            onHeightChanged: if (expanded && (interacted || trigger?.sectionOverrides.applications)) Qt.callLater(reveal)
        }
    }

    ScrollView {
        id: scroll
        objectName: "monitorScroll"
        anchors.fill: parent
        anchors.margins: 14
        contentWidth: availableWidth
        clip: true
        Connections {
            target: root
            function onTriggerChanged() {
                const view = scroll.contentItem as Flickable;
                if (view)
                    view.contentY = view.originY;
            }
        }
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: body
            width: scroll.availableWidth
            spacing: 10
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
            Caption {
                objectName: "monitorEmpty"
                visible: root.available && root.noOtherSections && !root.settings.showGpu
                text: qsTr("All sections are hidden. Choose Panel sections in the widget settings.")
            }
            // Keep open menus stable across samples. Switching widgets starts a
            // fresh set of controls, even when both use the same order.
            Repeater {
                model: root.sectionOrder.split(",").map(id => ({id, owner: root.trigger}))
                delegate: Loader {
                    required property var modelData
                    readonly property string section: modelData.id
                    objectName: "monitorSection-" + section
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    readonly property string key: "show" + section.charAt(0).toUpperCase() + section.slice(1)
                    visible: root.available && root.settings[key] === true && (section !== "gpu" || root.noOtherSections
                        || root.trigger?.cards.length > 0 || root.trigger?.gpuSelection !== "auto" || root.trigger?.showGpu)
                    sourceComponent: root.sections[section]
                }
            }
        }
    }
}
