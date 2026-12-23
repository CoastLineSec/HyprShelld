pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property var weather
    signal dismissRequested()

    objectName: "weatherPanel"
    implicitWidth: 384
    implicitHeight: 356 + (showAlerts ? 42 : 0)
    focus: true
    clip: true
    Keys.onEscapePressed: dismissRequested()

    property string pinnedPlace: ""
    readonly property var forecast: WeatherFormat.forecastFor(weather.state, pinnedPlace)
    readonly property bool independent: !!pinnedPlace && weather.state.place?.id !== pinnedPlace
    readonly property bool busy: independent ? !!forecast.busy : weather.busy
    readonly property string error: independent ? forecast.error ?? "" : weather.error
    readonly property bool configured: forecast.configured === true
    readonly property var current: configured ? forecast.current : null
    readonly property var today: configured ? forecast.daily?.[0] : null
    readonly property var alerts: configured && forecast.alerts?.enabled ? forecast.alerts : null
    readonly property int alertCount: alerts?.items?.length ?? 0
    readonly property bool showAlerts: alertCount > 0 || (!!alerts?.stale && !alerts?.busy)
    readonly property bool readings: Number.isFinite(current?.temp)
    readonly property string units: forecast.units ?? "metric"
    readonly property string status: {
        if (!weather.available)
            return qsTr("Weather service unavailable");
        if (forecast.missingPlace)
            return qsTr("Saved place unavailable. Choose a place in this widget’s settings.");
        if (forecast.paused)
            return qsTr("Updates paused");
        if (error)
            return error;
        if (!configured)
            return qsTr("Choose a place and a provider in Weather. Forecasts stay off until you save your choice.");
        if (busy)
            return qsTr("Updating…");
        if (forecast.stale)
            return qsTr("Outdated forecast");
        return readings ? "" : qsTr("No forecast available");
    }

    // Some sources switch to six-hour periods further into the forecast.
    readonly property var hours: {
        const rows = forecast.hourly ?? [];
        if (!readings || !rows.length)
            return [];
        const limit = rows[0].time + 24 * 3600;
        return rows.filter(row => row.interval === 1 && row.time < limit);
    }
    readonly property int pageSize: width < 336 ? 3 : 4
    readonly property bool rtl: LayoutMirroring.enabled
    readonly property string placeId: forecast.place?.id ?? ""
    property int start: 0
    onPlaceIdChanged: start = 0
    onHoursChanged: if (start >= hours.length) start = 0
    onPageSizeChanged: start = 0

    function launch(time) {
        if (pinnedPlace && configured)
            weather.openPlace(pinnedPlace, time);
        else
            weather.openApp(time);
        dismissRequested();
    }

    component Caption: Label {
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        elide: Text.ElideRight
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 5
        RowLayout {
            Layout.fillWidth: true
            BarPanelHeading {
                objectName: "weatherPlace"
                text: root.configured ? root.forecast.place?.label || root.forecast.place?.name || qsTr("Weather") : qsTr("Weather")
            }
            ShellToolButton {
                objectName: "weatherRefresh"
                text: qsTr("Refresh")
                visible: root.configured
                enabled: root.weather.available && !root.forecast.paused && !root.busy
                onClicked: {
                    if (root.pinnedPlace)
                        root.weather.refreshPlace(root.pinnedPlace);
                    else
                        root.weather.refresh();
                }
            }
        }
        ShellButton {
            id: alertsButton
            objectName: "weatherAlerts"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.showAlerts
            text: !root.alertCount ? qsTr("Alerts unavailable")
                : (root.alerts?.stale ? qsTr("Last reported · %1") : qsTr("Alert · %1"))
                    .arg(root.alerts.items[0].event)
                    + (root.alertCount > 1 ? qsTr(" +%1").arg(root.alertCount - 1) : "")
            Accessible.name: text
            contentItem: Caption {
                text: alertsButton.text
                font.weight: Font.DemiBold
                color: root.alerts?.stale ? ShellTheme.onSurfaceMuted : ShellTheme.warning
            }
            onClicked: root.launch(0)
        }
        Item { Layout.fillHeight: true; visible: !root.readings }
        WeatherIcon {
            visible: !root.readings
            Layout.alignment: Qt.AlignHCenter
            size: 52
            reading: null
        }
        Caption {
            objectName: "weatherStatus"
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.status
            maximumLineCount: root.readings ? 1 : 5
            wrapMode: Text.Wrap
            horizontalAlignment: root.readings ? Text.AlignLeft : Text.AlignHCenter
            color: root.forecast.stale || root.error ? ShellTheme.warning : ShellTheme.onSurfaceMuted
        }
        BarPanelCard {
            Layout.fillWidth: true
            Layout.preferredHeight: 78
            visible: root.readings
            RowLayout {
                anchors.fill: parent
                anchors.margins: 9
                spacing: 8
                WeatherIcon {
                    size: root.width < 336 ? 32 : 46
                    reading: root.current
                }
                Caption {
                    text: WeatherFormat.temperature(root.current?.temp, root.units, true)
                    font.pixelSize: root.width < 336 ? 23 : 30
                    font.weight: Font.Medium
                    color: ShellTheme.onSurface
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Caption {
                        Layout.fillWidth: true
                        text: WeatherFormat.condition(root.current)
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: Number.isFinite(root.current?.feels)
                        text: qsTr("Feels like %1").arg(WeatherFormat.temperature(root.current?.feels, root.units))
                    }
                    Caption {
                        Layout.fillWidth: true
                        visible: !!root.today
                        text: (root.today?.partial ? qsTr("Remaining ↑%1  ↓%2") : qsTr("High %1  Low %2"))
                            .arg(WeatherFormat.temperature(root.today?.high, root.units))
                            .arg(WeatherFormat.temperature(root.today?.low, root.units))
                    }
                }
            }
        }
        Caption {
            Layout.fillWidth: true
            visible: root.readings
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Wind %1  ·  Humidity %2")
                .arg(WeatherFormat.wind(root.current?.wind, root.units)
                     + (Number.isFinite(root.current?.direction) ? " " + WeatherFormat.direction(root.current.direction) : ""))
                .arg(WeatherFormat.percent(root.current?.humidity))
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.hours.length > 0
            spacing: 4
            ShellToolButton {
                objectName: "weatherEarlier"
                Layout.preferredWidth: 25
                text: root.rtl ? "›" : "‹"
                font.pixelSize: 19
                Accessible.name: qsTr("Earlier hours")
                enabled: root.start > 0
                onClicked: root.start = Math.max(0, root.start - root.pageSize)
            }
            Repeater {
                model: root.hours.slice(root.start, root.start + root.pageSize)
                delegate: AbstractButton {
                    id: hour

                    required property var modelData
                    required property int index
                    objectName: "weatherHour" + index
                    Layout.fillWidth: true
                    Layout.preferredWidth: 64
                    Layout.preferredHeight: 92
                    padding: 3
                    hoverEnabled: true
                    readonly property bool chance: Number.isFinite(modelData.probability)
                    readonly property bool hasPrecipitation: chance || Number.isFinite(modelData.precip)
                    readonly property string precipitation: chance ? WeatherFormat.percent(modelData.probability)
                        : WeatherFormat.precipitation(modelData.precip, root.units)
                    Accessible.name: [WeatherFormat.date(modelData), WeatherFormat.hour(modelData),
                        modelData.abbreviation || "", WeatherFormat.condition(modelData),
                        WeatherFormat.temperature(modelData.temp, root.units, true),
                        hasPrecipitation ? (chance ? qsTr("Precipitation chance %1") : qsTr("Precipitation %1"))
                            .arg(precipitation) : ""].join(" ")
                    onClicked: root.launch(modelData.time)
                    Keys.onReturnPressed: click()
                    Keys.onEnterPressed: click()
                    background: BarPanelCard {
                        hovered: hour.hovered
                        focused: hour.visualFocus
                    }
                    contentItem: ColumnLayout {
                        spacing: 0
                        Caption {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            font.pixelSize: 12
                            minimumPixelSize: 9
                            fontSizeMode: Text.HorizontalFit
                            text: WeatherFormat.hour(hour.modelData)
                        }
                        WeatherIcon {
                            Layout.alignment: Qt.AlignHCenter
                            size: 23
                            reading: hour.modelData
                        }
                        Caption {
                            Layout.alignment: Qt.AlignHCenter
                            color: ShellTheme.onSurface
                            font.weight: Font.DemiBold
                            text: WeatherFormat.temperature(hour.modelData.temp, root.units)
                        }
                        Caption {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            font.pixelSize: 12
                            minimumPixelSize: 9
                            fontSizeMode: Text.HorizontalFit
                            color: ShellTheme.info
                            text: hour.precipitation
                            visible: hour.hasPrecipitation
                        }
                    }
                }
            }
            Item {
                Layout.fillWidth: true
                Layout.preferredWidth: Math.max(0, root.pageSize + root.start - root.hours.length) * 64
                visible: Layout.preferredWidth > 0
            }
            ShellToolButton {
                objectName: "weatherLater"
                Layout.preferredWidth: 25
                text: root.rtl ? "‹" : "›"
                font.pixelSize: 19
                Accessible.name: qsTr("Later hours")
                enabled: root.start + root.pageSize < root.hours.length
                onClicked: root.start += root.pageSize
            }
        }
        Item { Layout.fillHeight: true }
        Caption {
            objectName: "weatherUpdated"
            Layout.fillWidth: true
            visible: root.configured && root.forecast.updated > 0
            horizontalAlignment: Text.AlignHCenter
            text: visible ? qsTr("Updated %1").arg(ShellTime.formatDateTime(new Date(root.forecast.updated * 1000), false)) : ""
        }
        RowLayout {
            Layout.fillWidth: true
            ShellToolButton {
                objectName: "weatherSource"
                visible: root.configured && !!root.forecast.provider
                text: WeatherFormat.source(root.forecast.provider) + " · CC BY 4.0"
                font.pixelSize: 12
                onClicked: root.weather.openSource()
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                objectName: "weatherOpen"
                text: root.configured || root.pinnedPlace ? qsTr("Open Weather") : qsTr("Set up Weather")
                focus: true
                highlighted: !root.configured
                onClicked: root.launch(0)
            }
        }
    }
}
