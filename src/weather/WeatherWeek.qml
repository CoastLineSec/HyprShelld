pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: week
    required property var days
    required property var current
    required property string units
    signal choose(string date)
    readonly property real minimum: Math.min(...days.map(row => row.low).filter(Number.isFinite))
    readonly property real maximum: Math.max(...days.map(row => row.high).filter(Number.isFinite))
    readonly property int inset: ControlMetrics.highContrast ? 12 : 6
    spacing: 0

    function fraction(value) {
        if (!Number.isFinite(value) || maximum <= minimum)
            return 0.5;
        return Math.min(1, Math.max(0, (value - minimum) / (maximum - minimum)));
    }

    function weekday(day) {
        const parts = day.date?.split("-") ?? [];
        if (parts.length !== 3)
            return WeatherFormat.unknown;
        const noon = new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]), 12);
        return noon.toLocaleDateString(Qt.locale(ShellTime.localeName || Qt.locale().name), "ddd");
    }

    Label {
        Layout.leftMargin: week.inset
        Layout.bottomMargin: 8
        text: qsTr("%1-day forecast").arg(week.days.length)
        font.pixelSize: 18
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
        Accessible.role: Accessible.Heading
    }
    Repeater {
        model: week.days
        delegate: ShellButton {
            id: day
            required property int index
            required property var modelData
            objectName: "weatherWeekDay" + index
            readonly property bool today: !!modelData.date && modelData.date === week.current.date
            readonly property bool rangeAvailable: Number.isFinite(modelData.low) && Number.isFinite(modelData.high)
            readonly property string low: WeatherFormat.temperature(modelData.low, week.units)
            readonly property string high: WeatherFormat.temperature(modelData.high, week.units)
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: Math.max(40, contentItem.implicitHeight + 10)
            flat: true
            horizontalPadding: week.inset
            verticalPadding: 0
            Accessible.name: [WeatherFormat.date(modelData), WeatherFormat.condition(modelData), low, high,
                modelData.partial ? qsTr("Partial day") : ""].filter(Boolean).join(", ")
            ToolTip.text: Accessible.name
            ToolTip.visible: hovered || visualFocus
            ToolTip.delay: 400
            onClicked: week.choose(modelData.date)
            contentItem: RowLayout {
                spacing: day.width < 300 ? 6 : 10
                Label {
                    objectName: "weatherWeekName" + day.index
                    Layout.preferredWidth: day.width < 300 ? 48 : 61
                    text: day.today ? qsTr("Today") : week.weekday(day.modelData)
                    color: ShellTheme.onSurface
                    font.weight: Font.Medium
                    font.pixelSize: Math.max(14, day.font.pixelSize)
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 10
                }
                WeatherIcon { reading: day.modelData; size: 23 }
                Label {
                    objectName: "weatherWeekLow" + day.index
                    Layout.preferredWidth: day.width < 300 ? 40 : 50
                    horizontalAlignment: Text.AlignRight
                    text: day.low
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: Math.max(14, day.font.pixelSize)
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 11
                }
                Rectangle {
                    id: range
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    implicitHeight: 5
                    radius: height / 2
                    color: ShellTheme.divider
                    LayoutMirroring.enabled: false
                    LayoutMirroring.childrenInherit: true
                    Rectangle {
                        visible: day.rangeAvailable
                        x: Math.min(week.fraction(day.modelData.low) * range.width, range.width - height)
                        width: Math.max(height, week.fraction(day.modelData.high) * range.width - x)
                        height: range.height
                        radius: range.radius
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Qt.hsla(ShellTheme.appAccent("Weather").hslHue, 0.94, 0.66, 1) }
                            GradientStop { position: 0.42; color: Qt.hsla(ShellTheme.appAccent("Files").hslHue, 0.57, 0.63, 1) }
                            GradientStop { position: 0.76; color: Qt.hsla(ShellTheme.warning.hslHue + 0.04, 1, 0.65, 1) }
                            GradientStop { position: 1; color: Qt.hsla(ShellTheme.appAccent("Clock").hslHue, 1, 0.68, 1) }
                        }
                    }
                    Rectangle {
                        visible: day.today && day.rangeAvailable && Number.isFinite(week.current.temp)
                        x: week.fraction(week.current.temp) * range.width - width / 2
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10
                        height: width
                        radius: width / 2
                        color: ShellTheme.onSurface
                        border.width: 2
                        border.color: ShellTheme.canvas
                    }
                }
                Label {
                    objectName: "weatherWeekHigh" + day.index
                    text: day.high
                    color: ShellTheme.onSurface
                    font.weight: Font.Medium
                    font.pixelSize: Math.max(14, day.font.pixelSize)
                    Layout.preferredWidth: day.width < 300 ? 42 : 50
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 11
                    horizontalAlignment: Text.AlignRight
                }
            }
            Rectangle {
                visible: day.index > 0 && !ControlMetrics.highContrast
                width: parent.width
                height: 1
                color: ShellTheme.divider
            }
        }
    }
}
