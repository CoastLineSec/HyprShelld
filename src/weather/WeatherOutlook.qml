pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: outlook
    objectName: "weatherOutlook"
    required property var weather
    required property double selectedTime
    signal picked(double time)

    readonly property var feed: weather.state.outlook ?? ({})
    readonly property bool watching: feed.enabled === true
    readonly property var rain: feed.rain ?? ({})
    readonly property var air: feed.air ?? ({})
    readonly property var hours: air.hourly ?? []
    readonly property var periods: rain.periods ?? []
    readonly property real peak: Math.max(0.1, ...periods.map(row => row.mm).filter(Number.isFinite))
    readonly property var sample: selectedTime > 0 ? hours.find(row => row.time === selectedTime) : air.current
    readonly property var labels: ({
        us: qsTr("US AQI"), eu: qsTr("European AQI"), pm25: "PM₂.₅", pm10: "PM₁₀",
        no2: qsTr("Nitrogen dioxide"), o3: qsTr("Ozone"), so2: qsTr("Sulfur dioxide"), co: qsTr("Carbon monoxide"),
        alder: qsTr("Alder"), birch: qsTr("Birch"), grass: qsTr("Grass"), mugwort: qsTr("Mugwort"),
        olive: qsTr("Olive"), ragweed: qsTr("Ragweed")
    })
    spacing: 10

    function stamp(seconds): string {
        return seconds > 0 ? ShellTime.formatDateTime(new Date(seconds * 1000), false, true) : "";
    }

    function status(data): string {
        const parts = [];
        if (data.error)
            parts.push(data.error);
        if (data.updated)
            parts.push(data.stale ? qsTr("Older forecast from %1").arg(stamp(data.updated))
                : qsTr("Updated %1").arg(stamp(data.updated)));
        else if (!data.error)
            parts.push(feed.busy ? qsTr("Loading…") : qsTr("Forecast unavailable."));
        return parts.join("  ·  ");
    }

    function facts(row, keys, unit): var {
        if (!row)
            return [];
        return keys.filter(key => Number.isFinite(row[key])).map(key => ({
            label: labels[key],
            value: row[key].toLocaleString(Qt.locale(), "f", unit ? 1 : 0) + unit
        }));
    }

    component Copy: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
        visible: text.length > 0
    }

    WeatherDetails {
        title: qsTr("Air quality and precipitation")
        description: qsTr("Enable forecasts for this saved place to send its coordinates to Open-Meteo. The free service is for noncommercial use. Times on this page use your computer’s time zone.")
        RowLayout {
            Layout.fillWidth: true
            Copy {
                id: placeLabel
                text: qsTr("Update forecasts for %1").arg(outlook.weather.state.place?.label ?? "")
            }
            ShellSwitch {
                objectName: "weatherEnableOutlook"
                Accessible.name: placeLabel.text
                enabled: outlook.weather.available
                checked: outlook.watching
                onToggled: {
                    outlook.weather.watchOutlook(checked, false);
                    checked = Qt.binding(() => outlook.watching);
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: outlook.watching && outlook.rain.supported === true
            Copy {
                id: notify
                text: qsTr("Notify me when precipitation may start within the next hour")
            }
            ShellSwitch {
                objectName: "weatherRainNotifications"
                Accessible.name: notify.text
                enabled: outlook.weather.available
                checked: outlook.feed.notify === true
                onToggled: {
                    outlook.weather.watchOutlook(true, checked);
                    checked = Qt.binding(() => outlook.feed.notify === true);
                }
            }
        }
        Copy {
            text: outlook.feed.notificationError || ""
            color: ShellTheme.error
        }
    }

    WeatherDetails {
        objectName: "weatherShortRange"
        visible: outlook.watching && outlook.rain.supported === true
        title: qsTr("Precipitation over the next two hours")
        description: outlook.status(outlook.rain)
        Repeater {
            model: outlook.periods
            delegate: RowLayout {
                id: slot
                required property var modelData
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                readonly property string span: ShellTime.formatTime(new Date(modelData.time * 1000), false)
                    + " – " + ShellTime.formatTime(new Date(modelData.end * 1000), false)
                Label {
                    text: slot.span
                    color: ShellTheme.onSurface
                    font.pixelSize: 13
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    implicitHeight: 8
                    color: ShellTheme.well
                    radius: height / 2
                    Rectangle {
                        width: Number.isFinite(slot.modelData.mm) ? parent.width * slot.modelData.mm / outlook.peak : 0
                        height: parent.height
                        color: ShellTheme.appAccent("Weather")
                        radius: height / 2
                    }
                }
                Label {
                    text: WeatherFormat.precipitation(slot.modelData.mm, outlook.weather.state.units)
                    color: ShellTheme.onSurface
                    font.pixelSize: 13
                }
            }
        }
        Copy {
            text: qsTr("Amounts cover each 15-minute interval. The model may interpolate between samples, so exact start times can vary.")
            font.pixelSize: 13
        }
    }
    WeatherDetails {
        objectName: "weatherAir"
        visible: outlook.watching
        title: qsTr("Air quality")
        description: outlook.status(outlook.air)
        facts: outlook.facts(outlook.sample, ["us", "eu"], "")
        RowLayout {
            Layout.fillWidth: true
            visible: outlook.hours.length > 0
            ShellComboBox {
                id: airTime
                objectName: "weatherAirTime"
                Accessible.name: qsTr("Air quality forecast time")
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: outlook.hours.map(row => outlook.stamp(row.time))
                readonly property int index: outlook.hours.findIndex(row => row.time === outlook.sample?.time)
                currentIndex: index
                onActivated: choice => {
                    outlook.picked(outlook.hours[choice].time);
                    currentIndex = Qt.binding(() => airTime.index);
                }
            }
            ShellButton {
                objectName: "weatherAirNow"
                visible: outlook.selectedTime > 0
                text: qsTr("Now")
                onClicked: outlook.picked(0)
            }
        }
        Copy {
            objectName: "weatherMissingAir"
            text: outlook.hours.length > 0 && !outlook.sample ? qsTr("No air quality estimate for this hour.") : ""
        }
    }
    WeatherDetails {
        objectName: "weatherPollutants"
        title: qsTr("Modeled pollutant concentrations")
        visible: outlook.watching && facts.length > 0
        facts: outlook.facts(outlook.sample, ["pm25", "pm10", "no2", "o3", "so2", "co"], " µg/m³")
    }
    WeatherDetails {
        objectName: "weatherPollen"
        title: qsTr("Pollen")
        visible: outlook.watching && facts.length > 0
        facts: outlook.facts(outlook.sample?.pollen, ["alder", "birch", "grass", "mugwort", "olive", "ragweed"], " grains/m³")
    }
    Copy {
        text: qsTr("Air quality and seasonal pollen forecasts by CAMS ENSEMBLE, CAMS Global and Open-Meteo. Pollen is available in parts of Europe. Short-range precipitation is available in parts of North America and Central Europe.")
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 13
    }
    ShellToolButton {
        text: qsTr("Open-Meteo data sources ↗")
        onClicked: Qt.openUrlExternally("https://open-meteo.com/en/docs/air-quality-api")
    }
}
