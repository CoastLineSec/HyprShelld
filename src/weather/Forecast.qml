pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: forecast
    objectName: "weatherForecast"
    required property string units
    required property var periods
    required property var days
    required property var reading
    required property bool inspecting
    signal picked(double time)

    readonly property int index: Math.max(0, days.findIndex(row => row.date === reading.date))
    readonly property var day: days[index] ?? ({})
    readonly property var samples: periods.filter(row => row.date === day.date)
    readonly property int current: Math.max(0, samples.findIndex(row => row.time === reading.time))
    readonly property bool compact: width < 635
    spacing: 10

    function minute(value): string {
        return Number.isInteger(value) && value >= 0 && value < 1440
            ? ShellTime.formatMinutes(value) : WeatherFormat.unknown;
    }

    function choose(index: int) {
        const choices = periods.filter(row => row.date === days[index].date);
        if (!choices.length)
            return;
        // Keep the local hour where available, including six-hour forecasts.
        const match = choices.find(row => row.timeLabel === reading.timeLabel);
        picked((match ?? choices[0]).time);
    }

    HourlyStrip {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        daily: true
        rows: forecast.days
        units: forecast.units
        selected: forecast.index
        onPicked: index => forecast.choose(index)
    }

    RowLayout {
        Layout.fillWidth: true
        Label {
            objectName: "weatherSummary"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            textFormat: Text.PlainText
            text: {
                const day = forecast.day;
                const parts = [WeatherFormat.date(day),
                    qsTr("H %1   L %2").arg(WeatherFormat.temperature(day.high, forecast.units))
                        .arg(WeatherFormat.temperature(day.low, forecast.units))];
                if (day.partial)
                    parts.push(qsTr("Partial day"));
                else if (Number.isFinite(day.precip))
                    parts.push(qsTr("%1 total precipitation").arg(WeatherFormat.precipitation(day.precip, forecast.units)));
                if (Number.isFinite(day.probability))
                    parts.push(qsTr("Peak chance %1").arg(WeatherFormat.percent(day.probability)));
                return parts.join("  ·  ");
            }
            color: ShellTheme.onBackground
            wrapMode: Text.Wrap
            font.weight: Font.Medium
            Accessible.role: Accessible.Heading
        }
        ShellButton {
            objectName: "weatherGraphNow"
            text: qsTr("Now")
            visible: forecast.inspecting
            onClicked: forecast.picked(0)
        }
    }

    ForecastGraph {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: forecast.samples.length > 0
        rows: forecast.samples
        current: forecast.current
        units: forecast.units
        onPicked: time => forecast.picked(time)
    }

    component Tile: ShellSectionBackground {
        id: tile
        required property string title
        required property string text
        visible: text.length > 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        implicitHeight: tileContent.implicitHeight + 24
        ColumnLayout {
            id: tileContent
            anchors.fill: parent
            anchors.margins: 12
            spacing: 5
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: tile.title
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: tile.text
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
            }
            Item { Layout.fillHeight: true }
        }
    }

    GridLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        columns: forecast.compact ? 1 : 2
        columnSpacing: 10
        rowSpacing: 10
        Tile {
            id: sunNote
            objectName: "weatherSun"
            title: qsTr("Sun")
            text: {
                const day = forecast.day;
                if (day.polarDay)
                    return qsTr("Sun above the horizon all day");
                if (day.polarNight)
                    return qsTr("Sun below the horizon all day");
                if (!Number.isInteger(day.sunrise) && !Number.isInteger(day.sunset))
                    return "";
                return qsTr("Sunrise %1  ·  Sunset %2").arg(forecast.minute(day.sunrise)).arg(forecast.minute(day.sunset));
            }
        }
        Tile {
            id: moonNote
            objectName: "weatherMoon"
            title: qsTr("Moon")
            text: {
                const day = forecast.day;
                const parts = [day.moonPhase];
                if (Number.isFinite(day.illumination))
                    parts.push(qsTr("%1 illuminated").arg(WeatherFormat.percent(day.illumination)));
                if (Number.isInteger(day.moonrise))
                    parts.push(qsTr("Moonrise %1").arg(forecast.minute(day.moonrise)));
                if (Number.isInteger(day.moonset))
                    parts.push(qsTr("Moonset %1").arg(forecast.minute(day.moonset)));
                return parts.filter(Boolean).join("  ·  ");
            }
        }
    }
    Label {
        Layout.fillWidth: true
        visible: sunNote.visible || moonNote.visible
        text: qsTr("Sun and moon estimates use local time at the selected place.")
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 12
        wrapMode: Text.Wrap
    }
}
