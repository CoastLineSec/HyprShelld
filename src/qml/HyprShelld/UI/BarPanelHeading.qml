import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Basic.Label {
    id: heading

    property bool compact: false
    property bool standalone: false
    property int inset: 0
    readonly property int markerInset: ControlMetrics.structured ? 9 : 0

    objectName: "barPanelHeading"
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    textFormat: Text.PlainText
    font.family: ShellTheme.fontFamily
    font.pixelSize: (ControlMetrics.precise ? 16 : ControlMetrics.structured ? 18
        : ControlMetrics.fluid ? 19 : 17) - (compact ? 1 : 0)
    font.weight: ControlMetrics.simple ? Font.Bold : Font.DemiBold
    color: ShellTheme.onSurface
    elide: wrapMode === Text.NoWrap ? Text.ElideRight : Text.ElideNone
    verticalAlignment: Text.AlignVCenter
    horizontalAlignment: standalone && ControlMetrics.fluid ? Text.AlignHCenter : Text.AlignLeft
    leftPadding: effectiveHorizontalAlignment === Text.AlignRight ? 0 : inset + markerInset
    rightPadding: effectiveHorizontalAlignment === Text.AlignLeft ? 0 : inset + markerInset
    Accessible.role: Accessible.Heading
    Accessible.name: text

    Rectangle {
        visible: ControlMetrics.structured && heading.width >= heading.markerInset
        x: heading.horizontalAlignment === Text.AlignHCenter
            ? Math.max(0, (heading.width - heading.contentWidth) / 2 - heading.markerInset)
            : heading.effectiveHorizontalAlignment === Text.AlignRight ? heading.width - heading.inset - width : heading.inset
        anchors.verticalCenter: parent.verticalCenter
        width: 3
        height: Math.min(heading.height, heading.font.pixelSize)
        radius: 1.5
        color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.primary
    }
}
