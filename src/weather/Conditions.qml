pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: conditions
    objectName: "weatherConditions"
    required property var reading
    required property var day
    required property string units
    required property bool inspecting
    signal showCurrent()

    readonly property bool compact: width < 560
    readonly property int inset: compact ? 14 : 22
    readonly property color secondaryInk: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
    spacing: ControlMetrics.panelGap + 3

    function temperature(value): string {
        return WeatherFormat.temperature(value, units);
    }

    function summary(): string {
        const values = [];
        if (Number.isFinite(reading.feels))
            values.push(qsTr("Feels like %1").arg(temperature(reading.feels)));
        if (Number.isFinite(day.high) && Number.isFinite(day.low)) {
            const range = qsTr("H %1   L %2").arg(temperature(day.high)).arg(temperature(day.low));
            values.push(day.partial ? qsTr("%1 (partial day)").arg(range) : range);
        }
        return values.join("    ");
    }

    ShellSectionBackground {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: hero.implicitHeight + 2 * conditions.inset
        color: ControlMetrics.highContrast ? ShellTheme.card
            : ShellTheme.overlay(conditions.reading.isDay === false ? ShellTheme.companion : ShellTheme.info,
                0.095, ShellTheme.card)

        ColumnLayout {
            id: hero
            anchors.fill: parent
            anchors.margins: conditions.inset
            spacing: conditions.compact ? 6 : 8
            RowLayout {
                Layout.fillWidth: true
                Label {
                    objectName: "weatherValidTime"
                    text: [conditions.inspecting ? qsTr("Selected forecast") : qsTr("Current estimate"),
                        conditions.reading.date ? WeatherFormat.date(conditions.reading) : "",
                        [WeatherFormat.hour(conditions.reading), conditions.reading.abbreviation].filter(Boolean).join(" ")
                    ].filter(Boolean).join("  ·  ")
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    color: conditions.secondaryInk
                }
                ShellButton {
                    objectName: "weatherNow"
                    visible: conditions.inspecting
                    text: qsTr("Now")
                    onClicked: conditions.showCurrent()
                }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: conditions.compact ? 2 : 3
                columnSpacing: conditions.compact ? 8 : 18
                rowSpacing: 4
                WeatherIcon {
                    reading: conditions.reading
                    size: conditions.compact ? 54 : 86
                    Accessible.ignored: true
                }
                Label {
                    objectName: "weatherTemperature"
                    text: WeatherFormat.temperature(conditions.reading.temp, conditions.units, true)
                    font.pixelSize: conditions.compact ? 46 : 64
                    font.weight: Font.Normal
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 28
                    color: ShellTheme.onSurface
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: conditions.compact ? hero.width - 66 : hero.width * 0.45
                    Layout.fillWidth: conditions.compact
                }
                ColumnLayout {
                    Layout.columnSpan: conditions.compact ? 2 : 1
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 5
                    Label {
                        objectName: "weatherCondition"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: WeatherFormat.condition(conditions.reading)
                        textFormat: Text.PlainText
                        font.pixelSize: conditions.compact ? 19 : 23
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                        wrapMode: Text.Wrap
                    }
                    Label {
                        objectName: "weatherRange"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: text.length > 0
                        text: conditions.summary()
                        color: conditions.secondaryInk
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }

    component Metric: ShellSectionBackground {
        id: metric
        required property string title
        required property string value
        property string extra: ""

        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        implicitHeight: contents.implicitHeight + 24
        Accessible.role: Accessible.StaticText
        Accessible.name: [title, value, extra].filter(Boolean).join(", ")

        ColumnLayout {
            id: contents
            anchors.fill: parent
            anchors.margins: 12
            spacing: 4
            Label {
                Layout.fillWidth: true
                text: metric.title
                textFormat: Text.PlainText
                font.pixelSize: 13
                color: conditions.secondaryInk
                wrapMode: Text.Wrap
                Accessible.ignored: true
            }
            Label {
                Layout.fillWidth: true
                text: metric.value
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                font.pixelSize: conditions.compact ? 18 : 20
                wrapMode: Text.Wrap
                Accessible.ignored: true
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: metric.extra
                textFormat: Text.PlainText
                color: conditions.secondaryInk
                font.pixelSize: 12
                wrapMode: Text.Wrap
                Accessible.ignored: true
            }
            Item { Layout.fillHeight: true }
        }
    }

    GridLayout {
        Layout.fillWidth: true
        columns: width < 620 ? 2 : 4
        rowSpacing: conditions.spacing
        columnSpacing: conditions.spacing

        Metric {
            objectName: "weatherWind"
            title: qsTr("Wind")
            value: WeatherFormat.wind(conditions.reading.wind, conditions.units)
            extra: {
                const r = conditions.reading;
                const values = [];
                if (Number.isFinite(r.direction))
                    values.push(qsTr("From %1").arg(WeatherFormat.direction(r.direction)));
                if (Number.isFinite(r.gust))
                    values.push(qsTr("Gusts %1").arg(WeatherFormat.wind(r.gust, conditions.units)));
                return values.join(" · ");
            }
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
            objectName: "weatherHumidity"
            title: qsTr("Humidity")
            value: WeatherFormat.percent(conditions.reading.humidity)
            extra: Number.isFinite(conditions.reading.dew)
                ? qsTr("Dew point %1").arg(conditions.temperature(conditions.reading.dew)) : ""
        }
        Metric {
            objectName: "weatherPressure"
            title: qsTr("Air pressure")
            value: WeatherFormat.pressure(conditions.reading.pressure, conditions.units)
        }
    }
}
