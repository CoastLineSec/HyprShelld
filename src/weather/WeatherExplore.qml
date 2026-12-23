pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: explore
    objectName: "weatherExplore"
    required property var weather
    property int index: 0

    readonly property string units: weather.state.units ?? "metric"
    readonly property var sources: [
        {key: "history", title: qsTr("Past years"), label: qsTr("Open-Meteo Historical Weather"),
            url: "https://open-meteo.com/en/docs/historical-weather-api",
            note: qsTr("Compare this date across the past five years using ERA5 model estimates. This short comparison is not a climate normal. Loading sends coordinates to Open-Meteo. The free service is for noncommercial use.")},
        {key: "marine", title: qsTr("Marine"), label: qsTr("Open-Meteo Marine"),
            url: "https://open-meteo.com/en/docs/marine-weather-api",
            note: qsTr("Load a marine model estimate near this place. Coordinates go to Open-Meteo. The free service is for noncommercial use. Do not use this estimate for navigation.")},
        {key: "tides", title: qsTr("Tides"), label: qsTr("NOAA CO-OPS"),
            url: "https://tidesandcurrents.noaa.gov/",
            note: qsTr("Load predictions for a nearby US coastal tide station. NOAA receives the station ID. Heights are relative to mean lower low water. Use official tide tables for navigation.")},
        {key: "storms", title: qsTr("Tropical storms"), label: qsTr("National Hurricane Center"),
            url: "https://www.nhc.noaa.gov/",
            note: qsTr("Check current advisories from the US National Hurricane Center. Coverage is regional. Follow official forecasts and local warnings.")}
    ]
    readonly property var source: sources[index]
    readonly property string kind: source.key
    readonly property var result: weather.state.explore?.[kind] ?? ({})
    readonly property var entries: result.items ?? []
    readonly property bool available: result.updated > 0
    spacing: 10

    function stamp(seconds): string {
        return seconds > 0 ? ShellTime.formatDateTime(new Date(seconds * 1000), false, true) : "";
    }

    function marineHeight(meters): string {
        if (!Number.isFinite(meters))
            return WeatherFormat.unknown;
        return units === "imperial" ? qsTr("%1 ft").arg((meters / 0.3048).toLocaleString(Qt.locale(), "f", 2))
            : qsTr("%1 m").arg(meters.toLocaleString(Qt.locale(), "f", 2));
    }

    function fact(label, value): var {
        return {label, value};
    }

    function coordinates(lat, lon): string {
        if (!Number.isFinite(lat) || !Number.isFinite(lon))
            return WeatherFormat.unknown;
        return qsTr("%1°, %2°").arg(lat.toLocaleString(Qt.locale(), "f", 2)).arg(lon.toLocaleString(Qt.locale(), "f", 2));
    }

    function officialUrl(url): bool {
        return typeof url === "string" && /^https:\/\/www\.nhc\.noaa\.gov\/[A-Za-z0-9._~%:/=?&-]+$/.test(url);
    }

    ShellChoice {
        objectName: "weatherExploreKind"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        model: explore.sources.map(source => source.title)
        Accessible.name: qsTr("Data to explore")
        currentIndex: explore.index
        onActivated: choice => explore.index = choice
    }

    WeatherDetails {
        title: explore.source.label
        description: explore.source.note
        Flow {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 8
            ShellButton {
                objectName: "weatherExploreLoad"
                text: explore.result.busy ? qsTr("Loading…") : explore.available ? qsTr("Update") : qsTr("Load")
                highlighted: true
                enabled: explore.weather.available && !explore.result.busy
                onClicked: explore.weather.explore(explore.kind)
            }
            ShellToolButton {
                text: qsTr("Visit provider ↗")
                onClicked: Qt.openUrlExternally(explore.source.url)
            }
        }
        Label {
            objectName: "weatherExploreError"
            text: explore.result.error || ""
            visible: text.length > 0
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            textFormat: Text.PlainText
            color: ShellTheme.error
            wrapMode: Text.Wrap
        }
        Label {
            visible: explore.available
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: qsTr("Last loaded %1. Times use your computer’s time zone.").arg(explore.stamp(explore.result.updated))
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
    }

    WeatherDetails {
        objectName: "weatherHistory"
        visible: explore.kind === "history" && explore.available && explore.entries.length > 0
        title: explore.result.period || qsTr("Same date in previous years")
        Repeater {
            model: explore.kind === "history" ? explore.entries : []
            delegate: RowLayout {
                id: year
                required property var modelData
                required property int index
                Layout.fillWidth: true
                Label {
                    text: year.modelData.year ?? ""
                    textFormat: Text.PlainText
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                }
                Label {
                    objectName: "weatherYear" + year.index
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("High %1  ·  Low %2  ·  Precipitation %3")
                        .arg(WeatherFormat.temperature(year.modelData.high, explore.units, true))
                        .arg(WeatherFormat.temperature(year.modelData.low, explore.units, true))
                        .arg(WeatherFormat.precipitation(year.modelData.precip, explore.units))
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    WeatherDetails {
        objectName: "weatherMarine"
        visible: explore.kind === "marine" && explore.available
        title: qsTr("Sea conditions")
        description: explore.stamp(explore.result.time)
        facts: {
            const row = explore.result;
            const values = [];
            if (Number.isFinite(row.waveHeight))
                values.push(explore.fact(qsTr("Wave height"), explore.marineHeight(row.waveHeight)));
            if (Number.isFinite(row.wavePeriod))
                values.push(explore.fact(qsTr("Wave period"), qsTr("%1 s").arg(row.wavePeriod.toLocaleString(Qt.locale(), "f", 1))));
            if (Number.isFinite(row.waveDirection))
                values.push(explore.fact(qsTr("Waves from"), WeatherFormat.direction(row.waveDirection)));
            if (Number.isFinite(row.swellHeight))
                values.push(explore.fact(qsTr("Swell height"), explore.marineHeight(row.swellHeight)));
            if (Number.isFinite(row.seaTemperature))
                values.push(explore.fact(qsTr("Sea temperature"), WeatherFormat.temperature(row.seaTemperature, explore.units, true)));
            return values;
        }
    }

    WeatherDetails {
        objectName: "weatherTides"
        visible: explore.kind === "tides" && explore.available && explore.entries.length > 0
        title: explore.result.station || qsTr("Tide predictions")
        description: qsTr("%1 away  ·  Datum %2").arg(WeatherFormat.distance(explore.result.distance, explore.units))
            .arg(explore.result.datum || WeatherFormat.unknown)
        Repeater {
            model: explore.kind === "tides" ? explore.entries : []
            delegate: Label {
                required property var modelData
                required property int index
                objectName: "weatherTide" + index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: [modelData.high ? qsTr("High tide") : qsTr("Low tide"), explore.marineHeight(modelData.height),
                    explore.stamp(modelData.time)].join("  ·  ")
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
            }
        }
    }

    Label {
        objectName: "weatherExploreEmpty"
        visible: explore.available && !explore.result.error && explore.kind !== "marine" && !explore.entries.length
        text: explore.kind === "storms" ? qsTr("No active systems reported in this advisory feed.")
            : qsTr("No data available for this place.")
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
    }

    Repeater {
        model: explore.kind === "storms" ? explore.entries : []
        delegate: WeatherDetails {
            id: storm
            required property var modelData
            required property int index
            objectName: "weatherStorm" + index
            title: [modelData.classification, modelData.name].filter(Boolean).join(" ")
            description: [modelData.advisory ? qsTr("Advisory %1").arg(modelData.advisory) : "",
                explore.stamp(modelData.time)].filter(Boolean).join("  ·  ")
            facts: [explore.fact(qsTr("Wind"), WeatherFormat.wind(modelData.wind, explore.units)),
                explore.fact(qsTr("Pressure"), WeatherFormat.pressure(modelData.pressure, explore.units)),
                explore.fact(qsTr("Position"), explore.coordinates(modelData.latitude, modelData.longitude))]
            ShellToolButton {
                objectName: "weatherAdvisory" + storm.index
                text: qsTr("Official advisory ↗")
                visible: explore.officialUrl(storm.modelData.url)
                onClicked: {
                    if (explore.officialUrl(storm.modelData.url))
                        Qt.openUrlExternally(storm.modelData.url);
                }
            }
        }
    }

    WeatherDetails {
        readonly property var place: explore.weather.state.place ?? ({})
        visible: Number.isFinite(place.lat) && Number.isFinite(place.lon)
        title: qsTr("Location")
        description: place.label ?? ""
        LocationActions {
            destination: Number.isFinite(explore.weather.state.place?.lat)
                && Number.isFinite(explore.weather.state.place?.lon)
                ? explore.weather.state.place.lat.toFixed(4) + ", " + explore.weather.state.place.lon.toFixed(4) : ""
        }
    }
}
