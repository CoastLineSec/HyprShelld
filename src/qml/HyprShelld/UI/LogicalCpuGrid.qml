pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property SystemMonitorButton trigger
    required property bool graphs
    readonly property var reading: trigger?.reading ?? null
    readonly property var ids: reading?.coreIds ?? []
    readonly property int count: ids.length
    readonly property bool expanded: visible && toggle.checked
    // Bound the number of canvases even on machines with hundreds of CPUs.
    readonly property int pageSize: 6
    readonly property int pages: Math.ceil(count / pageSize)
    property int page: 0
    onCountChanged: page = 0
    onVisibleChanged: {
        if (!visible)
            toggle.checked = false;
    }
    visible: count > 0 && trigger?.displaySettings?.showCores !== false && !!trigger?.sectionExpanded("cpu")
    spacing: 6
    objectName: "logicalCpus"

    RowLayout {
        Layout.fillWidth: true
        spacing: 4
        ShellButton {
            id: toggle
            objectName: "coreToggle"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 32
            checkable: true
            text: qsTr("Logical CPUs (%1)").arg(root.count) + (checked ? "  ▴" : "  ▾")
            Accessible.name: qsTr("Logical CPUs (%1)").arg(root.count)
            Accessible.description: checked ? qsTr("Collapse CPU details") : qsTr("Expand CPU details")
            onCheckedChanged: if (!checked) root.page = 0
        }
        ShellButton {
            objectName: "previousCorePage"
            Layout.preferredWidth: 32
            Layout.preferredHeight: 32
            visible: root.expanded && root.pages > 1
            enabled: root.page > 0
            text: "‹"
            Accessible.name: qsTr("Previous CPUs")
            onClicked: --root.page
        }
        Label {
            visible: root.expanded && root.pages > 1
            text: qsTr("%1 / %2").arg(root.page + 1).arg(root.pages)
            font.pixelSize: 12
            color: ShellTheme.onSurfaceMuted
        }
        ShellButton {
            objectName: "nextCorePage"
            Layout.preferredWidth: 32
            Layout.preferredHeight: 32
            visible: root.expanded && root.pages > 1
            enabled: root.page + 1 < root.pages
            text: "›"
            Accessible.name: qsTr("Next CPUs")
            onClicked: ++root.page
        }
    }
    GridLayout {
        Layout.fillWidth: true
        visible: root.expanded
        columns: width >= 224 ? 2 : 1
        columnSpacing: 16
        rowSpacing: 6
        Repeater {
            model: root.expanded ? Math.max(0, Math.min(root.pageSize, root.count - root.page * root.pageSize)) : 0
            delegate: ColumnLayout {
                id: cell
                required property int index
                readonly property int slot: root.page * root.pageSize + index
                readonly property int cpuId: root.ids[slot] ?? -1
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        objectName: "logicalCpuLabel" + cell.index
                        text: qsTr("CPU %1").arg(cell.cpuId)
                        font.pixelSize: 12
                        color: ShellTheme.onSurfaceMuted
                        elide: Text.ElideRight
                    }
                    Label {
                        objectName: "logicalCpuValue" + cell.index
                        text: root.trigger?.percentage(root.reading?.coreUsage?.[cell.slot] ?? -1) ?? ""
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        font.features: ({"tnum": 1})
                        color: ShellTheme.onSurface
                    }
                }
                PerformanceGraph {
                    objectName: "logicalCpuGraph" + cell.index
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: 34
                    visible: root.graphs
                    metric: "cores"
                    seriesIndex: cell.slot
                    samples: root.graphs ? (root.reading?.coreSamples ?? []) : []
                }
            }
        }
    }
}
