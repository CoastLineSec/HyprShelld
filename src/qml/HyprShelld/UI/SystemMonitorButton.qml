pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

AbstractButton {
    id: root
    property var monitor: null
    property var displaySettings: SystemMonitorWidgetSettings.defaults
    property string edge: "top"
    property bool selected: false
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property bool showCpu: displaySettings.metrics !== "memory"
    readonly property bool showMemory: displaySettings.metrics !== "cpu"
    readonly property bool showValues: displaySettings.display !== "icon"
    readonly property bool useGiB: displaySettings.display === "usage"
    readonly property bool stackedReadout: (showCpu && cpu.stacked) || (showMemory && memory.stacked)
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
    readonly property string summary: available
        ? qsTr("CPU %1\nMemory %2 · %3 of %4").arg(cpuDetails ? cpuText + " · " + cpuDetails : cpuText).arg(memoryText).arg(used).arg(total)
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
                || monitor.vms?.status !== reading.vms?.status || monitor.time - reading.time >= refreshMs)
            reading = monitor;
    }

    objectName: "systemMonitorButton"
    padding: 0
    implicitWidth: vertical ? 40 : Math.max(40, faces.implicitWidth + 12)
    implicitHeight: vertical ? Math.max(40, faces.implicitHeight + 6) : 40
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
        id: metric
        required property bool isCpu
        readonly property bool stacked: face.column
        width: root.vertical ? root.width : face.width
        height: root.vertical ? face.height : root.height

        BarIconReadout {
            id: face
            prefix: metric.isCpu ? "systemCpu" : "systemMemory"
            settings: root.displaySettings
            vertical: root.vertical
            availableWidth: root.width
            availableHeight: root.height
            horizontalInset: root.vertical ? 1 : 0
            plainIconSize: 20
            valueText: !root.showValues ? "" : metric.isCpu ? root.cpuText : root.useGiB ? root.used : root.memoryText
            referenceText: !metric.isCpu && root.useGiB ? qsTr("000.0 GiB") : qsTr("100%")
            narrowText: !metric.isCpu && root.useGiB ? valueText.replace(" ", "\n") : valueText
            preferLineBreaks: !metric.isCpu && root.useGiB
            icons: Shape {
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
                        path: metric.isCpu
                            ? "M4 4H16V16H4Z M8 8H12V12H8Z M7 2V4 M13 2V4 M7 16V18 M13 16V18 M2 7H4 M2 13H4 M16 7H18 M16 13H18"
                            : "M1.5 5H18.5V14H1.5Z M5 8V11 M10 8V11 M15 8V11 M4 14V16 M8 14V16 M12 14V16 M16 14V16"
                    }
                }
            }
        }
    }
    contentItem: Item {
        Grid {
            id: faces
            anchors.centerIn: parent
            columns: root.vertical || !root.showCpu || !root.showMemory ? 1 : 2
            spacing: root.vertical ? 6 : 10
            Metric { id: cpu; isCpu: true; visible: root.showCpu }
            Metric { id: memory; isCpu: false; visible: root.showMemory }
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.summary
    }
}
