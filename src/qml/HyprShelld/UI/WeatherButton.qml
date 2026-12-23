pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    id: root

    property var forecast: ({})
    property var displaySettings: WeatherWidgetSettings.defaults
    readonly property string placeId: displaySettings.placeId ?? ""
    property string edge: "top"
    property bool selected: false
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property bool stackedReadout: face.column
    readonly property var current: forecast.configured ? forecast.current : null
    readonly property var alerts: forecast.configured && forecast.alerts?.enabled ? forecast.alerts.items ?? [] : []
    readonly property bool feels: displaySettings.display === "feels"
    readonly property string readout: displaySettings.display === "icon" ? ""
        : WeatherFormat.temperature(feels ? current?.feels : current?.temp, forecast.units, displaySettings.showUnit)
    readonly property string summary: {
        if (forecast.missingPlace)
            return qsTr("Saved place unavailable. Choose a place in this widget’s settings.");
        if (!forecast.configured)
            return qsTr("Choose a place in Weather");
        const place = forecast.place?.label || forecast.place?.name || qsTr("Weather");
        const actual = WeatherFormat.temperature(current?.temp, forecast.units, true);
        const description = [place, actual + " · " + WeatherFormat.condition(current)];
        if (alerts.length)
            description.push((forecast.alerts.stale ? qsTr("Last reported · %1") : qsTr("Weather alert · %1"))
                .arg(alerts[0].event));
        if (feels)
            description.push(qsTr("Feels like %1").arg(WeatherFormat.temperature(current?.feels, forecast.units, true)));
        if (forecast.paused || forecast.stale)
            description.push(forecast.paused ? qsTr("Updates paused") : qsTr("Outdated forecast"));
        if (forecast.provider)
            description.push(WeatherFormat.source(forecast.provider));
        return description.join("\n");
    }

    objectName: "weatherButton"
    padding: 0
    implicitWidth: !face.showsValue || vertical ? 40
        : Math.max(40, 12 + (displaySettings.layout === "stacked" ? Math.max(face.graphicWidth, face.labelWidth)
            : face.graphicWidth + 4 + face.labelWidth))
    implicitHeight: !face.showsValue || !vertical ? 40 : Math.max(40, Math.ceil(face.height) + 6)
    hoverEnabled: true
    text: qsTr("Weather")
    Accessible.name: text
    Accessible.description: summary
    Accessible.ignored: !enabled
    Accessible.checkable: true
    Accessible.checked: selected
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()

    background: BarWidgetBackground {
        control: root
        selected: root.selected
        height: face.showsValue && (root.vertical || face.column) ? parent.height : Math.min(parent.height, 32)
    }
    contentItem: Item {
        BarIconReadout {
            id: face
            prefix: "weather"
            settings: root.displaySettings
            vertical: root.vertical
            availableWidth: root.width
            availableHeight: root.height
            plainIconSize: 20
            valueText: root.readout
            valueColor: root.forecast.paused || root.forecast.stale ? ShellTheme.onSurfaceMuted : ShellTheme.onSurface
            // Reserve room for a minus sign or a third digit across forecast changes.
            referenceText: root.displaySettings.showUnit ? "−00°F" : "−00°"
            narrowText: root.displaySettings.showUnit ? valueText.replace("°", "\n°") : valueText
            icons: WeatherIcon {
                anchors.centerIn: parent
                reading: root.current
                size: face.iconSize
                Rectangle {
                    objectName: "weatherAlertIndicator"
                    visible: root.alerts.length > 0
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: -1
                    width: 9
                    height: width
                    radius: width / 2
                    border.width: 1
                    border.color: ShellTheme.card
                    color: root.forecast.alerts?.stale ? ShellTheme.onSurfaceMuted : ShellTheme.warning
                    Accessible.ignored: true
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
