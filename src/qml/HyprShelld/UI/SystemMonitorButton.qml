pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

AbstractButton {
    id: root
    property var monitor: null
    property var applicationWindows: []
    property bool applicationSourceReady: false
    // Overrides belong to this opening of this widget, never to the saved layout.
    property var sectionOverrides: ({})
    readonly property bool applicationsExpanded: available && displaySettings.showApplications === true
        && sectionExpanded("applications")

    function sectionExpanded(section: string): bool {
        return sectionOverrides[section] ?? (displaySettings.expandedSections
            ?? SystemMonitorWidgetSettings.defaults.expandedSections).split(",").includes(section);
    }

    function toggleSection(section: string): void {
        sectionOverrides = Object.assign({}, sectionOverrides, { [section]: !sectionExpanded(section) });
    }

    property bool canCloseApplications: false
    signal closeApplicationRequested(var windows)
    property var displaySettings: SystemMonitorWidgetSettings.defaults
    property string edge: "top"
    property bool selected: false
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property bool showCpu: !["memory", "gpu"].includes(displaySettings.metrics)
    readonly property bool showMemory: !["cpu", "gpu"].includes(displaySettings.metrics)
    readonly property bool showGpu: ["gpu", "all"].includes(displaySettings.metrics)
    property string gpuOverride: ""
    readonly property string gpuSelection: gpuOverride || displaySettings.gpuDevice || "auto"
    readonly property var cards: reading?.gpus ?? []
    readonly property var gpu: gpuSelection === "auto" ? cards[0] : cards.find(card => card.id === gpuSelection)
    readonly property string gpuText: percentage(gpu?.busy ?? -1)
    onSelectedChanged: {
        if (!selected) {
            gpuOverride = "";
            sectionOverrides = {};
        }
    }
    onDisplaySettingsChanged: {
        gpuOverride = "";
        sectionOverrides = {};
    }
    readonly property bool graphMode: ["graph", "graph-percent"].includes(displaySettings.display)
    readonly property bool showValues: displaySettings.display !== "icon" && displaySettings.display !== "graph"
    readonly property int graphLength: Number(displaySettings.graphWidth ?? "48")
    readonly property int graphDurationMs: Number(displaySettings.graphHistory ?? "30") * 1000
    readonly property int metricCount: Number(showCpu) + Number(showMemory) + Number(showGpu)
    // Request the saved size independently of what the region grants. Shorten
    // each trace before reducing labels, and recover without changing settings.
    readonly property real graphSlot: ((vertical ? height - 6 : width - 12)
        - (metricCount - 1) * faces.spacing) / metricCount
    readonly property real preferredGraphs: (showCpu ? cpu.preferredLength : 0)
        + (showMemory ? memory.preferredLength : 0) + (showGpu ? graphics.preferredLength : 0)
        + (metricCount - 1) * faces.spacing
    readonly property bool useGiB: displaySettings.display === "usage"
    readonly property bool stackedReadout: (showCpu && cpu.stacked) || (showMemory && memory.stacked) || (showGpu && graphics.stacked)
    readonly property int refreshMs: displaySettings.refresh === "5s" ? 5000 : displaySettings.refresh === "2s" ? 2000 : 0
    property var reading: null
    readonly property bool available: !!reading?.available
    readonly property string cpuText: percentage(reading?.cpuPercent ?? -1)
    readonly property string memoryText: percentage(reading?.memoryPercent ?? -1)
    readonly property string used: amount(reading?.usedKiB ?? -1)
    readonly property string total: amount(reading?.totalKiB ?? -1)
    readonly property string cpuDetails: {
        if (!available)
            return "";
        const parts = [];
        if (displaySettings.showTemperature !== false && reading.temperature > 0)
            parts.push(qsTr("%1 °C").arg(reading.temperature.toLocaleString(Qt.locale(), "f", 0)));
        if (displaySettings.showFrequency !== false && reading.frequency > 0)
            parts.push(reading.frequency >= 1000
                ? qsTr("%1 GHz").arg((reading.frequency / 1000).toLocaleString(Qt.locale(), "f", 2))
                : qsTr("%1 MHz").arg(reading.frequency.toLocaleString(Qt.locale(), "f", 0)));
        return parts.join(" · ");
    }
    readonly property string gpuSummary: showGpu && available
        ? "\n" + (gpu ? qsTr("%1 · %2").arg(gpu.name).arg(gpuText)
            + (gpu.clientActivity && gpu.busy >= 0 ? qsTr(" · busiest visible engine class") : "")
            : qsTr("GPU unavailable")) : ""
    readonly property string summary: available
        ? qsTr("CPU %1\nMemory %2 · %3 of %4").arg(cpuDetails ? cpuText + " · " + cpuDetails : cpuText).arg(memoryText).arg(used).arg(total) + gpuSummary
        : reading?.status || qsTr("Waiting for hyprhwmon.")

    function percentage(value: real): string {
        return value < 0 ? "—" : qsTr("%1%").arg(value.toLocaleString(Qt.locale(), "f", 0));
    }

    function amount(kib: real): string {
        return kib < 0 ? "—" : qsTr("%1 GiB").arg((kib / 1048576).toLocaleString(Qt.locale(), "f", 1));
    }

    // Throttle each instance independently without changing the daemon's interval.
    onRefreshMsChanged: reading = monitor
    onMonitorChanged: {
        if (!monitor?.available || !reading?.available || !refreshMs || monitor.time <= reading.time
                || monitor.gpus?.length !== reading.gpus?.length
                || monitor.gpus?.some((card, i) => card.id !== reading.gpus[i]?.id
                    || (card.busy >= 0) !== (reading.gpus[i]?.busy >= 0))
                || monitor.storage?.inventory !== reading.storage?.inventory
                || monitor.vms?.status !== reading.vms?.status || monitor.time - reading.time >= refreshMs)
            reading = monitor;
    }

    objectName: "systemMonitorButton"
    padding: 0
    implicitWidth: vertical ? 40 : Math.max(40, (graphMode ? preferredGraphs : faces.implicitWidth) + 12)
    implicitHeight: vertical ? Math.max(40, (graphMode ? preferredGraphs : faces.implicitHeight) + 6) : 40
    hoverEnabled: true
    text: qsTr("System Monitor")
    Accessible.name: text
    Accessible.description: summary
    Accessible.ignored: !enabled
    Accessible.checkable: true
    Accessible.checked: selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: Rectangle {
        anchors.centerIn: parent
        width: parent.width
        height: root.vertical || root.stackedReadout ? parent.height : Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline
    }

    component Metric: Item {
        id: readout
        required property string kind
        readonly property bool isCpu: kind === "Cpu"
        readonly property bool isGpu: kind === "Gpu"
        readonly property bool memoryAmount: kind === "Memory" && root.useGiB
        readonly property bool stacked: face.column
        readonly property real preferredLength: !root.showValues ? root.graphLength
            : root.vertical ? root.graphLength + 1 + face.labelHeight
            : root.displaySettings.layout === "stacked" ? Math.max(root.graphLength, face.labelWidth)
            : root.graphLength + 4 + face.labelWidth
        width: root.vertical ? root.width : face.width
        height: root.vertical ? face.height : root.height

        BarIconReadout {
            id: face
            prefix: "system" + readout.kind
            settings: root.displaySettings
            vertical: root.vertical
            availableWidth: root.width
            availableHeight: root.height
            horizontalInset: root.vertical ? 1 : 0
            plainIconSize: 20
            valueText: !root.showValues ? "" : readout.isCpu ? root.cpuText : readout.isGpu ? root.gpuText : readout.memoryAmount ? root.used : root.memoryText
            referenceText: readout.memoryAmount ? qsTr("000.0 GiB") : qsTr("100%")
            narrowText: readout.memoryAmount ? valueText.replace(" ", "\n") : valueText
            preferLineBreaks: readout.memoryAmount
            forceStack: root.graphMode && (root.vertical || root.graphSlot < labelWidth + 24)
            // A very short side rail may have room for just one row per metric.
            compactRow: root.graphMode && root.vertical && showsValue && root.graphSlot < labelHeight + 15
            readonly property real reserved: !showsValue ? 0 : root.vertical
                ? (column ? labelHeight + gap : 0) : (column ? 0 : labelWidth + gap)
            readonly property real length: Math.min(root.graphLength, Math.max(12, root.graphSlot - reserved))
            readonly property real depth: compactRow ? Math.max(8, Math.floor(root.width * 0.27))
                : root.vertical ? Math.min(iconSize, Math.max(1, root.width - 2)) : iconSize
            graphicWidth: !root.graphMode ? iconSize : root.vertical ? depth : length
            graphicHeight: !root.graphMode ? iconSize : root.vertical ? length : depth
            icons: [
                Loader {
                    active: root.graphMode && readout.visible
                    anchors.fill: parent
                    sourceComponent: MonitorMiniGraph {
                        objectName: face.prefix + "MiniGraph"
                        vertical: root.vertical
                        durationMs: root.graphDurationMs
                        samples: !root.available ? [] : readout.isGpu ? root.gpu?.samples ?? [] : root.reading.samples ?? []
                        metric: readout.isCpu ? "cpu" : readout.isGpu ? "busy" : "memory"
                        accent: readout.isCpu ? ShellTheme.primary : readout.isGpu ? ShellTheme.secondary : ShellTheme.companion
                        showPlaceholder: !root.showValues
                    }
                },
                Shape {
                    visible: !root.graphMode
                    anchors.centerIn: parent
                    width: 20
                    height: 20
                    scale: face.iconSize / 20
                    ShapePath {
                        strokeColor: root.available ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                        strokeWidth: 1.55
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        joinStyle: ShapePath.RoundJoin
                        PathSvg {
                            path: readout.isGpu
                                ? "M1 3H3V16 M3 5H18V14H3 M7 14V16H14V14 M14 9.5A3 3 0 1 1 8 9.5A3 3 0 1 1 14 9.5Z"
                                : readout.isCpu
                                ? "M4 4H16V16H4Z M8 8H12V12H8Z M7 2V4 M13 2V4 M7 16V18 M13 16V18 M2 7H4 M2 13H4 M16 7H18 M16 13H18"
                                : "M1.5 5H18.5V14H1.5Z M5 8V11 M10 8V11 M15 8V11 M4 14V16 M8 14V16 M12 14V16 M16 14V16"
                        }
                    }
                }
            ]
        }
    }
    contentItem: Item {
        Grid {
            id: faces
            anchors.centerIn: parent
            // Last resort when even the compact readouts exceed the slot.
            scale: !root.graphMode ? 1 : root.vertical ? Math.min(1, root.height / Math.max(1, height))
                : Math.min(1, root.width / Math.max(1, width))
            columns: root.vertical ? 1 : root.metricCount
            spacing: root.vertical ? 6 : 10
            Metric { id: cpu; kind: "Cpu"; visible: root.showCpu }
            Metric { id: memory; kind: "Memory"; visible: root.showMemory }
            Metric { id: graphics; kind: "Gpu"; visible: root.showGpu }
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.summary
    }
}
