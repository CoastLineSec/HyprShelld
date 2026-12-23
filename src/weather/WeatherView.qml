pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: view
    objectName: "weatherView"
    required property var weather
    property bool settingsOpen: false
    // Keep an app activation from the bar until the first snapshot arrives.
    property double requestedHour: 0
    readonly property var snapshot: weather.state
    readonly property bool setup: settingsOpen || (!snapshot.configured && weather.available)
    readonly property string units: snapshot.units || "metric"
    readonly property var hours: {
        const rows = snapshot.hourly ?? [];
        if (!rows.length)
            return [];
        return rows.filter(row => row.time < rows[0].time + 86400 && row.interval === 1);
    }
    readonly property int selected: requestedHour > 0 ? hours.findIndex(row => row.time === requestedHour) : -1
    readonly property var reading: selected >= 0 ? hours[selected] : snapshot.current ?? ({})
    readonly property var day: (snapshot.daily ?? []).find(row => row.date === reading.date) ?? ({})
    readonly property bool hasForecast: Number.isFinite(reading.temp)
    readonly property string provider: WeatherFormat.source(snapshot.provider)
    readonly property string notice: {
        const messages = [];
        if (!weather.available)
            messages.push(qsTr("Weather service unavailable."));
        if (snapshot.paused)
            messages.push(qsTr("Updates paused."));
        if (snapshot.stale && hasForecast)
            messages.push(qsTr("Showing an older forecast."));
        if (weather.error)
            messages.push(weather.error);
        else if (!hasForecast && !snapshot.paused && weather.available)
            messages.push(weather.busy ? qsTr("Getting the forecast…") : qsTr("No forecast available."));
        return messages.join(" ");
    }

    function refresh() {
        if (!weather.busy && !snapshot.paused)
            weather.refresh();
    }
    Shortcut {
        sequence: "F5"
        enabled: !view.setup && view.enabled
        onActivated: view.refresh()
    }
    Shortcut {
        sequence: "Ctrl+,"
        enabled: !view.setup && view.enabled
        onActivated: view.settingsOpen = true
    }
    Shortcut {
        sequence: "Esc"
        enabled: !view.setup && view.requestedHour > 0
        onActivated: view.requestedHour = 0
    }

    Loader {
        anchors.fill: parent
        active: view.setup
        focus: active
        sourceComponent: WeatherPreferences {
            weather: view.weather
            onFinished: changed => {
                if (changed)
                    view.requestedHour = 0;
                view.settingsOpen = false;
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: view.width < 500 ? 12 : 20
        visible: !view.setup
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    objectName: "weatherPlace"
                    text: view.snapshot.place?.label || qsTr("Weather")
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    color: ShellTheme.onBackground
                    font.pixelSize: view.width < 600 ? 18 : 24
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Label {
                    text: view.snapshot.place?.zone ?? ""
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    elide: Text.ElideRight
                }
            }
            ShellToolButton {
                objectName: "weatherRefresh"
                text: view.weather.busy ? qsTr("Updating…") : qsTr("Refresh")
                enabled: !view.weather.busy && !view.snapshot.paused
                onClicked: view.refresh()
            }
            ShellToolButton {
                objectName: "weatherSettings"
                text: qsTr("Settings")
                onClicked: view.settingsOpen = true
            }
        }

        ShellScrollView {
            id: scroll
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.minimumHeight: 0
            stableGutter: true
            clip: true
            revealFocus: true
            contentWidth: availableWidth

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 12
                Label {
                    objectName: "weatherNotice"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: text.length > 0
                    text: view.notice
                    textFormat: Text.PlainText
                    color: view.weather.error ? ShellTheme.error : ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                Conditions {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: view.hasForecast
                    reading: view.reading
                    day: view.day
                    units: view.units
                    inspecting: view.selected >= 0
                    onShowCurrent: view.requestedHour = 0
                }
                HourlyStrip {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: view.hours.length > 0
                    hours: view.hours
                    units: view.units
                    selected: view.selected
                    onPicked: time => view.requestedHour = time
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: view.snapshot.configured === true
                    Label {
                        objectName: "weatherUpdated"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: view.snapshot.updatedLabel
                            ? qsTr("Forecast updated %1").arg(view.snapshot.updatedLabel)
                            : qsTr("Model forecast")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                    }
                    ShellToolButton {
                        objectName: "weatherSource"
                        text: qsTr("Data by %1 ↗").arg(view.provider)
                        Accessible.description: qsTr("Open provider credits in your browser")
                        onClicked: view.weather.openSource()
                    }
                }
            }
        }
    }
}
