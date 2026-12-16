pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

ShellButton {
    id: root

    implicitHeight: 44
    horizontalPadding: ControlMetrics.fluid ? 18 : ControlMetrics.precise ? 10 : 14
    font.family: ShellTheme.fontFamily

    contentItem: Label {
        text: root.text
        textFormat: Text.PlainText
        font: root.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: !root.enabled ? ShellTheme.onSurfaceDisabled
            : root.highlighted || root.checked ? ShellTheme.primaryForeground : ShellTheme.onSurface
    }
}
