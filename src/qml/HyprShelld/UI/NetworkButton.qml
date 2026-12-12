pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.Client
import "NetworkTraffic.js" as Traffic

AbstractButton {
    id: root

    required property var network
    property string edge: "top"
    property bool selected: false
    property var displaySettings: ({})
    property var metrics: source
    readonly property string face: displaySettings.face ?? "icon"
    readonly property bool side: FrameGeometry.vertical(edge)
    readonly property bool stacked: side || displaySettings.layout === "stacked"
    readonly property bool graph: face === "graph"
    readonly property bool rates: face === "rates"
    readonly property bool hasReadout: face !== "icon"
    readonly property bool bits: displaySettings.unit === "bits"
    readonly property string rateText: !metrics.available ? "—"
        : side ? compactRate(metrics.down, "↓") + "\n" + compactRate(metrics.up, "↑")
        : "↓" + Traffic.amount(metrics.down, bits, true) + "  ↑" + Traffic.amount(metrics.up, bits, true)

    function compactRate(value: real, prefix: string): string {
        return prefix + Traffic.amount(value, bits, true).split(" ").join("").replace(/(bit|B)\/s$/, "");
    }

    NetworkMetricsClient {
        id: source
        active: root.enabled && root.visible && root.metrics === source && (root.rates || root.graph)
        interfaceName: root.network?.interfaceName ?? ""
    }
    readonly property string summary: glyph.connected && network?.connectionName
        ? qsTr("%1 · %2").arg(glyph.statusText).arg(network.connectionName) : glyph.statusText

    objectName: "networkButton"
    implicitWidth: hasReadout && !side ? Math.ceil(faceItem.implicitWidth) + 12 : 40
    implicitHeight: hasReadout && side ? Math.ceil(faceItem.implicitHeight) + 8 : 40
    padding: 0
    hoverEnabled: true
    text: qsTr("Network")
    Accessible.name: text
    Accessible.description: enabled ? summary + (rates && metrics.available ? " · " + rateText : "") : ""
    Accessible.ignored: !enabled
    Accessible.checkable: true
    Accessible.checked: selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: Rectangle {
        anchors.centerIn: parent
        width: parent.width
        height: root.side || (root.stacked && root.hasReadout) ? parent.height : Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline
    }
    contentItem: Item {
        BarWidgetFace {
            id: faceItem
            stackAlignment: root.stacked && root.hasReadout ? root.displaySettings.stackAlignment ?? "center" : "center"
            implicitWidth: root.stacked ? Math.max(glyph.width, readout.width)
                : glyph.width + (root.hasReadout ? 4 + readout.width : 0)
            implicitHeight: root.hasReadout && root.stacked ? glyph.height + readout.height : Math.max(glyph.height, readout.height)
            width: Math.min(parent.width, implicitWidth)
            height: implicitHeight
            scale: Math.min(1, parent.height / Math.max(1, height))

            NetworkIcon {
                id: glyph
                width: 24
                height: root.stacked && root.hasReadout ? 18 : 24
                x: root.stacked ? faceItem.rowX(width) : 0
                y: root.stacked ? 0 : (faceItem.height - height) / 2
                scale: root.stacked && root.hasReadout ? 0.67 : 0.8
                kind: root.network?.kind ?? "unavailable"
                strength: root.network?.strength ?? -1
            }
            Item {
                id: readout
                visible: root.hasReadout
                readonly property var lines: label.text.split("\n")
                FontMetrics { id: labelMetrics; font: label.font }
                width: !root.hasReadout ? 0 : Math.min(root.side ? Math.max(0, root.width - 4) : 130,
                    root.graph ? 42 : Math.ceil(Math.max(...lines.map(line => labelMetrics.advanceWidth(line)))))
                height: !root.hasReadout ? 0 : root.graph ? 16 : Math.ceil(labelMetrics.lineSpacing * lines.length)
                x: root.stacked ? faceItem.rowX(width) : glyph.width + 4
                y: root.stacked ? glyph.height : (faceItem.height - height) / 2
                Label {
                    id: label
                    anchors.fill: parent
                    visible: !root.graph || !root.metrics.available
                    text: root.graph ? "—" : root.rates ? root.rateText : root.network?.connectionName || glyph.statusText
                    textFormat: Text.PlainText
                    horizontalAlignment: faceItem.textAlignment
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    font.pixelSize: root.side ? 10 : 12
                    color: ShellTheme.onSurface
                }
                NetworkTrafficChart {
                    anchors.fill: parent
                    visible: root.graph && root.metrics.available
                    compact: true
                    values: visible ? root.metrics.samples : []
                }
            }
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.summary
    }
}
