pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root
    required property var samples
    required property string metric
    required property int durationMs
    required property bool vertical
    required property color accent
    required property bool showPlaceholder
    readonly property real latest: samples.length ? samples[samples.length - 1][metric] ?? -1 : -1
    readonly property bool measured: Number.isFinite(latest) && latest >= 0 && latest <= 100
    Accessible.ignored: true

    // Rotate only the plot. Time follows the bar and the value stays upright.
    PerformanceGraph {
        objectName: root.objectName + "Plot"
        anchors.centerIn: parent
        width: root.vertical ? root.height : root.width
        height: root.vertical ? root.width : root.height
        rotation: root.vertical ? 90 : 0
        compact: true
        visible: root.measured
        samples: visible ? root.samples : []
        metric: root.metric
        durationMs: root.durationMs
        accent: root.accent
    }
    Text {
        anchors.centerIn: parent
        visible: root.showPlaceholder && !root.measured
        font.family: ShellTheme.fontFamily
        font.pixelSize: Math.min(14, root.height)
        color: ShellTheme.onSurfaceMuted
        text: "—"
        Accessible.ignored: true
    }
}
