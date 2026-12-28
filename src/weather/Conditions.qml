pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: conditions
    objectName: "weatherConditions"
    required property var reading
    required property var current
    required property var day
    required property var days
    required property var hours
    required property var place
    required property string units
    required property string zoneName
    required property bool inspecting
    required property int selected
    signal showCurrent()
    signal picked(int index)
    signal chooseDay(string date)

    readonly property bool compact: width < 770
    readonly property int inset: compact ? 18 : 28
    readonly property color secondaryInk: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
    readonly property string validTime: [inspecting ? qsTr("Selected forecast") : qsTr("Current estimate"),
        reading.date ? WeatherFormat.date(reading) : "", WeatherFormat.hour(reading),
        zoneName].filter(Boolean).join("  ·  ")
    spacing: 0

    function temperature(value): string {
        return WeatherFormat.temperature(value, units);
    }

    Item {
        id: hero
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        // Reserve the time row even in the current view, so hourly targets
        // stay under the pointer as the selection changes.
        implicitHeight: Math.max(conditions.compact ? 175 : 202, caption.implicitHeight + 16)
        WeatherSky {
            id: sky
            anchors.fill: parent
            reading: conditions.reading
            day: conditions.day
            textWidth: caption.anchors.leftMargin + Math.max(placeLabel.paintedWidth + 25,
                temperatureLabel.width + metrics.spacing + Math.max(conditionLabel.paintedWidth, rangeLabel.paintedWidth),
                conditions.inspecting ? stamp.paintedWidth : 0)
        }
        ColumnLayout {
            id: caption
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: conditions.inspecting ? 0 : (selectedTime.height + spacing) / 2
            anchors.left: parent.left
            anchors.leftMargin: conditions.compact ? conditions.inset : 36
            width: parent.width - anchors.leftMargin * 2
            spacing: -6
            RowLayout {
                Layout.fillWidth: true
                spacing: 9
                Label {
                    id: placeLabel
                    objectName: "weatherPlaceName"
                    text: conditions.place.name || conditions.place.label || qsTr("Weather")
                    textFormat: Text.PlainText
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: conditions.compact ? caption.width - 32 : caption.width * 0.6
                    wrapMode: Text.Wrap
                    font.pixelSize: conditions.compact ? 21 : 24
                    font.weight: Font.Medium
                    color: sky.ink
                    Accessible.role: Accessible.Heading
                }
                ShellGlyph { name: "navigation"; size: 16; color: sky.ink }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                id: metrics
                Layout.fillWidth: true
                spacing: conditions.compact ? 12 : 22
                Control {
                    id: temperatureLabel
                    objectName: "weatherTemperature"
                    readonly property string text: WeatherFormat.temperature(conditions.reading.temp, conditions.units, true)
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: conditions.compact ? caption.width * 0.44 : caption.width * 0.33
                    contentItem: Label {
                        text: conditions.temperature(conditions.reading.temp)
                        font.pixelSize: conditions.compact ? 66 : 91
                        font.weight: Font.Normal
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 28
                        color: sky.ink
                        Accessible.ignored: true
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 4
                    Label {
                        id: conditionLabel
                        objectName: "weatherCondition"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: WeatherFormat.condition(conditions.reading)
                        textFormat: Text.PlainText
                        font.pixelSize: conditions.compact ? 17 : 21
                        font.weight: Font.DemiBold
                        color: sky.ink
                        wrapMode: Text.Wrap
                    }
                    Label {
                        id: rangeLabel
                        objectName: "weatherRange"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: text.length > 0
                        text: !Number.isFinite(conditions.day.high) || !Number.isFinite(conditions.day.low) ? ""
                            : qsTr("H %1   ·   L %2").arg(conditions.temperature(conditions.day.high))
                                .arg(conditions.temperature(conditions.day.low))
                              + (conditions.day.partial ? qsTr(" (partial day)") : "")
                        font.pixelSize: 15
                        font.weight: Font.Medium
                        color: sky.ink
                        wrapMode: Text.Wrap
                    }
                }
            }
            RowLayout {
                id: selectedTime
                opacity: conditions.inspecting ? 1 : 0
                enabled: conditions.inspecting
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    id: stamp
                    objectName: "weatherSelectedTime"
                    Accessible.ignored: !conditions.inspecting
                    Accessible.description: conditions.place.zone ?? ""
                    text: conditions.validTime
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: sky.ink
                }
                ShellButton {
                    objectName: "weatherNow"
                    Accessible.ignored: !conditions.inspecting
                    text: qsTr("Now")
                    onClicked: conditions.showCurrent()
                }
            }
        }
    }

    GridLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.margins: conditions.inset
        columns: conditions.compact ? 1 : 3
        rowSpacing: 18
        columnSpacing: conditions.inset
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 509
            Layout.alignment: Qt.AlignTop
            spacing: 16
            HourlyStrip {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: conditions.hours.length > 0
                rows: conditions.hours
                units: conditions.units
                selected: conditions.selected
                onPicked: index => conditions.picked(index)
            }
            Rectangle {
                visible: conditions.hours.length > 0
                Layout.fillWidth: true
                implicitHeight: 1
                color: ShellTheme.divider
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.maximumHeight: implicitHeight
                Layout.topMargin: 5
                Layout.alignment: Qt.AlignTop
                spacing: conditions.compact ? 8 : 18
                Metric {
                    objectName: "weatherWind"
                    title: qsTr("Wind")
                    glyph: "wind"
                    value: WeatherFormat.wind(conditions.reading.wind, conditions.units)
                    extra: Number.isFinite(conditions.reading.direction)
                        ? WeatherFormat.direction(conditions.reading.direction) : ""
                }
                Divider {}
                Metric {
                    objectName: "weatherHumidity"
                    title: qsTr("Humidity")
                    glyph: "droplets"
                    value: WeatherFormat.percent(conditions.reading.humidity)
                }
                Divider {}
                Metric {
                    objectName: "weatherUv"
                    title: qsTr("UV index")
                    glyph: "sun"
                    readonly property int uv: Number.isFinite(conditions.reading.uv) ? Math.round(conditions.reading.uv) : -1
                    value: uv < 0 ? WeatherFormat.unknown : uv.toString()
                    extra: uv < 0 ? "" : uv < 3 ? qsTr("Low") : uv < 6 ? qsTr("Moderate")
                        : uv < 8 ? qsTr("High") : uv < 11 ? qsTr("Very high") : qsTr("Extreme")
                }
            }
        }
        Divider { visible: !conditions.compact && conditions.days.length > 0 }
        WeatherWeek {
            visible: conditions.days.length > 0
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 320
            Layout.alignment: Qt.AlignTop
            days: conditions.days.slice(0, 7)
            units: conditions.units
            current: conditions.current
            onChoose: date => conditions.chooseDay(date)
        }
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: ShellTheme.divider
    }
    Label {
        objectName: "weatherValidTime"
        Layout.fillWidth: true
        Layout.leftMargin: conditions.inset
        Layout.rightMargin: conditions.inset
        Layout.topMargin: 12
        text: conditions.validTime
        textFormat: Text.PlainText
        color: conditions.secondaryInk
        wrapMode: Text.Wrap
    }
    GridLayout {
        Layout.fillWidth: true
        Layout.leftMargin: conditions.inset
        Layout.rightMargin: conditions.inset
        Layout.topMargin: 10
        columns: conditions.compact ? 2 : 5
        columnSpacing: 14
        rowSpacing: 12
        Metric {
            title: qsTr("Feels like")
            value: WeatherFormat.temperature(conditions.reading.feels, conditions.units, true)
        }
        Metric {
            objectName: "weatherPrecipitation"
            readonly property bool probability: Number.isFinite(conditions.reading.probability)
            readonly property string amount: WeatherFormat.precipitation(conditions.reading.precip, conditions.units)
            title: probability ? qsTr("Precipitation chance") : qsTr("Precipitation")
            value: probability ? WeatherFormat.percent(conditions.reading.probability) : amount
            extra: {
                const interval = conditions.reading.interval;
                if (!Number.isFinite(interval))
                    return "";
                const span = interval === 1 ? qsTr("1 hour") : qsTr("%1 hours").arg(interval);
                return probability && Number.isFinite(conditions.reading.precip) ? amount + " · " + span : span;
            }
        }
        Metric {
            title: qsTr("Gusts")
            value: WeatherFormat.wind(conditions.reading.gust, conditions.units)
        }
        Metric {
            title: qsTr("Dew point")
            value: conditions.temperature(conditions.reading.dew)
        }
        Metric {
            objectName: "weatherPressure"
            title: qsTr("Air pressure")
            value: WeatherFormat.pressure(conditions.reading.pressure, conditions.units)
        }
    }

    component Divider: Rectangle {
        Layout.fillHeight: true
        implicitWidth: 1
        color: ShellTheme.divider
    }

    component Metric: ColumnLayout {
        id: metric
        required property string title
        required property string value
        property string extra: ""
        property string glyph: ""
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignTop
        spacing: 4
        Accessible.role: Accessible.StaticText
        Accessible.name: [title, value, extra].filter(Boolean).join(", ")
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ShellGlyph { visible: !!metric.glyph; name: metric.glyph; size: 16; color: conditions.secondaryInk }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: metric.title
                textFormat: Text.PlainText
                font.pixelSize: 13
                color: conditions.secondaryInk
                wrapMode: Text.Wrap
                Accessible.ignored: true
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                Layout.alignment: Qt.AlignBaseline
                Layout.minimumWidth: 0
                readonly property bool split: !!metric.glyph && metric.value !== WeatherFormat.unknown
                text: split ? metric.value.split(/[ %]/)[0] : metric.value
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                font.pixelSize: metric.glyph ? 25 : 16
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 12
                Accessible.ignored: true
            }
            Label {
                Layout.alignment: Qt.AlignBaseline
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: [metric.glyph ? metric.value.replace(/^[^ %]+/, "").trim() : "", metric.extra].filter(Boolean).join(" ")
                textFormat: Text.PlainText
                color: conditions.secondaryInk
                font.pixelSize: 13
                wrapMode: Text.Wrap
                Accessible.ignored: true
            }
        }
    }
}
