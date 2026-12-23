pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: view
    objectName: "weatherView"
    required property var weather
    property var mapEngine: null
    property int previousPage: 0
    property bool settingsOpen: false
    // Keep an app activation from the bar until the first snapshot arrives.
    property double requestedHour: 0
    readonly property var snapshot: weather.state
    readonly property var places: snapshot.places ?? []
    property bool switching: false
    readonly property bool setup: settingsOpen || (!snapshot.configured && weather.available)
    readonly property string units: snapshot.units || "metric"
    property int page: 0
    readonly property var periods: snapshot.hourly ?? []
    readonly property var days: snapshot.daily ?? []
    readonly property var hours: {
        const rows = periods;
        if (!rows.length)
            return [];
        return rows.filter(row => row.time < rows[0].time + 86400 && row.interval === 1);
    }
    readonly property int selected: requestedHour > 0 ? hours.findIndex(row => row.time === requestedHour) : -1
    readonly property var picked: requestedHour > 0 ? periods.find(row => row.time === requestedHour) : null
    readonly property var reading: picked ?? snapshot.current ?? ({})
    readonly property var day: days.find(row => row.date === reading.date) ?? ({})
    readonly property bool detailed: page === 1 && days.length > 0
    readonly property var alerts: snapshot.alerts ?? ({})
    readonly property var warnings: alerts.enabled ? alerts.items ?? [] : []
    readonly property bool hasForecast: Number.isFinite(reading.temp)
    readonly property string provider: WeatherFormat.source(snapshot.provider)
    readonly property string notice: {
        const messages = [];
        if (!weather.available)
            messages.push(qsTr("Weather service unavailable."));
        if (snapshot.offline)
            messages.push(page < 2 && hasForecast ? qsTr("Offline. Showing a saved forecast.") : qsTr("Offline."));
        if (snapshot.paused)
            messages.push(qsTr("Updates paused."));
        if (page < 2 && snapshot.stale && hasForecast)
            messages.push(qsTr("Showing an older forecast."));
        if (weather.error)
            messages.push(weather.error);
        else if (page < 2 && !hasForecast && !snapshot.paused && weather.available)
            messages.push(weather.busy ? qsTr("Getting the forecast…") : qsTr("No forecast available."));
        return messages.join(" ");
    }

    function refresh() {
        if (!weather.busy && !snapshot.paused)
            weather.refresh();
    }
    onPageChanged: {
        const viewport = scroll.contentItem as Flickable;
        if (viewport)
            viewport.contentY = viewport.originY;
    }
    Connections {
        target: view.weather
        function onConfigurationFinished(ok) {
            if (view.switching && ok)
                view.requestedHour = 0;
            view.switching = false;
        }
    }
    Shortcut {
        sequence: "F5"
        enabled: !view.setup && view.enabled
        onActivated: view.refresh()
    }
    Shortcut {
        sequence: "Ctrl+,"
        enabled: !view.setup && view.enabled && !view.switching
        onActivated: view.settingsOpen = true
    }
    Shortcut {
        sequence: "Esc"
        enabled: !view.setup && (mapView.active || view.requestedHour > 0)
        onActivated: {
            if (mapView.active)
                view.page = view.previousPage;
            else
                view.requestedHour = 0;
        }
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

    Loader {
        id: mapView
        anchors.fill: parent
        anchors.margins: view.width < 500 ? 12 : 20
        active: !view.setup && view.page === 3 && !!view.mapEngine && view.snapshot.configured === true
        focus: active
        sourceComponent: WeatherMap {
            engine: view.mapEngine
            snapshot: view.snapshot
            selectedTime: view.requestedHour
            onClosed: view.page = view.previousPage
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: view.width < 500 ? 12 : 20
        visible: !view.setup && !mapView.active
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
                    visible: view.places.length < 2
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
                ShellComboBox {
                    id: cities
                    objectName: "weatherSwitch"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: view.places.length >= 2
                    enabled: view.weather.available && !view.switching
                    model: view.places
                    textRole: "label"
                    Accessible.name: qsTr("Saved places")
                    readonly property int activePlace: view.places.findIndex(place => place.id === view.snapshot.place?.id)
                    currentIndex: activePlace
                    onActivated: index => {
                        currentIndex = Qt.binding(() => cities.activePlace);
                        if (index >= 0 && index < view.places.length && index !== activePlace) {
                            view.switching = true;
                            view.weather.configure(view.places[index], view.snapshot.provider, view.units);
                        }
                    }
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
                enabled: !view.switching
                onClicked: view.settingsOpen = true
            }
        }

        ShellChoice {
            objectName: "weatherPages"
            visible: view.snapshot.configured === true
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            model: [qsTr("Overview"), qsTr("Forecast"),
                view.warnings.length ? qsTr("Alerts (%1)").arg(view.warnings.length) : qsTr("Alerts"),
                qsTr("Maps"), qsTr("Air and rain"), qsTr("Explore")]
            currentIndex: view.page
            Accessible.name: qsTr("Weather view")
            onActivated: index => {
                if (index === 3)
                    view.previousPage = view.page;
                view.page = index;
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
                ShellItemDelegate {
                    id: banner
                    objectName: "weatherAlertBanner"
                    visible: view.page < 2 && view.alerts.enabled === true
                        && (view.warnings.length > 0 || view.alerts.stale === true || !!view.alerts.error)
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    selectedOption: true
                    text: {
                        const entries = view.warnings;
                        if (!entries.length)
                            return view.alerts.busy ? qsTr("Checking for alerts…") : qsTr("Alerts unavailable.");
                        const prefix = view.alerts.stale || view.alerts.error ? qsTr("Saved alerts") : qsTr("Weather alerts");
                        return qsTr("%1 (%2)  ·  %3").arg(prefix).arg(entries.length).arg(entries[0].event);
                    }
                    Accessible.name: text
                    contentItem: Label {
                        text: banner.text
                        textFormat: Text.PlainText
                        color: ShellTheme.onSurface
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                    onClicked: view.page = 2
                }
                Conditions {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: view.page === 0 && view.hasForecast
                    reading: view.reading
                    day: view.day
                    units: view.units
                    inspecting: !!view.picked
                    onShowCurrent: view.requestedHour = 0
                }
                HourlyStrip {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: view.page === 0 && view.hours.length > 0
                    rows: view.hours
                    units: view.units
                    selected: view.selected
                    onPicked: index => view.requestedHour = view.hours[index].time
                }
                Loader {
                    active: view.detailed
                    visible: active
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    sourceComponent: Forecast {
                        units: view.units
                        periods: view.periods
                        days: view.days
                        reading: view.reading
                        inspecting: !!view.picked
                        onPicked: time => view.requestedHour = time
                    }
                }
                Loader {
                    active: view.page === 2
                    visible: active
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    sourceComponent: WeatherAlerts { weather: view.weather }
                }
                Loader {
                    active: view.page === 4
                    visible: active
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    sourceComponent: WeatherOutlook {
                        weather: view.weather
                        selectedTime: view.requestedHour
                        onPicked: time => view.requestedHour = time
                    }
                }
                Loader {
                    active: view.page === 5
                    visible: active
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    sourceComponent: WeatherExplore { weather: view.weather }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: view.page < 2 && view.snapshot.configured === true
                    Label {
                        objectName: "weatherUpdated"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        readonly property string stamp: view.snapshot.updatedDate && view.snapshot.updatedTime
                            ? WeatherFormat.date({date: view.snapshot.updatedDate}) + "  "
                                + WeatherFormat.hour({timeLabel: view.snapshot.updatedTime})
                            : view.snapshot.updatedLabel || ""
                        text: stamp
                            ? qsTr("Forecast updated %1").arg(stamp)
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
