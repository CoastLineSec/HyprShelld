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
    readonly property bool canRefresh: weather.available && snapshot.configured === true
        && !weather.busy && !snapshot.paused && !switching
    readonly property string zoneName: {
        const revision = ShellTime.formatter.revision;
        const id = snapshot.place?.zone ?? "";
        const zone = Number.isFinite(reading.time)
            ? ShellTime.formatter.formatTimeZone(id, new Date(reading.time * 1000))
            : ShellTime.formatter.formatTimeZone(id);
        return zone || reading.abbreviation || id.split("/").pop().replace(/_/g, " ");
    }
    // A provider timestamp alone does not mean that a usable reading survived.
    readonly property string updateTime: {
        if (!hasForecast || snapshot.updated === 0)
            return "";
        if (snapshot.updatedDate && snapshot.updatedTime)
            return WeatherFormat.date({date: snapshot.updatedDate}) + "  "
                + WeatherFormat.hour({timeLabel: snapshot.updatedTime});
        const label = snapshot.updatedTime || snapshot.updatedLabel;
        return label ? WeatherFormat.hour({timeLabel: label}) : "";
    }
    readonly property bool saved: hasForecast && (!weather.available || !!snapshot.paused
        || !!snapshot.offline || !!snapshot.stale || !!snapshot.expired)
    readonly property string notice: {
        const messages = [];
        if (!weather.available)
            messages.push(qsTr("Weather service unavailable"));
        if (snapshot.offline)
            messages.push(qsTr("Offline"));
        if (snapshot.paused)
            messages.push(qsTr("Updates paused"));
        if (page < 2 && saved) {
            if (snapshot.expired || snapshot.stale)
                messages.push(updateTime ? qsTr("Older forecast from %1").arg(updateTime) : qsTr("Older forecast"));
            else
                messages.push(updateTime ? qsTr("Saved forecast from %1").arg(updateTime) : qsTr("Saved forecast"));
        } else if (page < 2 && !hasForecast && weather.available) {
            messages.push(weather.busy ? qsTr("Getting the forecast…") : qsTr("No forecast available"));
        }
        if (weather.error)
            messages.push(weather.error);
        return messages.join(qsTr("  ·  "));
    }

    function refresh() {
        if (canRefresh)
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

    ShellAppHeader {
        id: header
        appId: "Weather"
        width: parent.width
        ShellAction {
            objectName: "weatherRefresh"
            glyph: "refresh-cw"
            hint: view.weather.busy ? qsTr("Updating…") : qsTr("Refresh")
            visible: !view.setup && !mapView.active
            enabled: view.canRefresh
            onClicked: view.refresh()
        }
        ShellAction {
            objectName: "weatherSettings"
            glyph: "search"
            hint: qsTr("Search places and settings")
            visible: !view.setup && !mapView.active
            enabled: !view.switching
            onClicked: view.settingsOpen = true
        }
        ShellAction {
            id: menuButton
            objectName: "weatherMenu"
            glyph: "ellipsis"
            hint: qsTr("Weather views")
            visible: !view.setup && !mapView.active && view.snapshot.configured === true
            onClicked: menu.open()
            Menu {
                id: menu
                objectName: "weatherViews"
                x: menuButton.width - width
                y: menuButton.height + 4
                width: 190
                Repeater {
                    model: pages.model
                    delegate: MenuItem {
                        required property int index
                        required property string modelData
                        text: modelData
                        checked: index === view.page
                        onTriggered: pages.select(index)
                    }
                }
            }
        }
    }

    Loader {
        anchors.fill: parent
        anchors.topMargin: header.height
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
        anchors.topMargin: header.height + anchors.margins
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
        anchors.margins: view.page === 0 ? 0 : view.width < 500 ? 12 : 20
        anchors.topMargin: header.height + anchors.margins
        visible: !view.setup && !mapView.active
        spacing: 10

        RowLayout {
            visible: view.page !== 0 || !view.hasForecast || view.places.length > 1
            Layout.fillWidth: true
            Layout.leftMargin: view.page === 0 ? 16 : 0
            Layout.rightMargin: Layout.leftMargin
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
                    text: view.zoneName
                    Accessible.description: view.snapshot.place?.zone ?? ""
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    elide: Text.ElideRight
                }
            }
        }

        ShellChoice {
            id: pages
            objectName: "weatherPages"
            visible: view.page !== 0 && view.snapshot.configured === true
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
            stableGutter: view.page !== 0
            HoverHandler { id: scrollHover }
            ScrollBar.vertical.opacity: view.page !== 0 || scrollHover.hovered || scroll.activeFocus
                || scroll.ScrollBar.vertical.active || ControlMetrics.highContrast ? 1 : 0
            clip: true
            revealFocus: true
            contentWidth: availableWidth

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 12
                Label {
                    objectName: "weatherNotice"
                    Layout.leftMargin: view.page === 0 ? 16 : 0
                    Layout.rightMargin: Layout.leftMargin
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: text.length > 0
                    text: view.notice
                    textFormat: Text.PlainText
                    color: view.weather.error ? ShellTheme.error : ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                ShellButton {
                    objectName: "weatherRetry"
                    visible: view.page < 2 && !view.hasForecast && view.canRefresh && !view.snapshot.offline
                    Layout.leftMargin: view.page === 0 ? 16 : 0
                    text: qsTr("Try again")
                    onClicked: view.refresh()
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
                    zoneName: view.zoneName
                    place: view.snapshot.place ?? ({})
                    days: view.days
                    hours: view.hours
                    selected: view.selected
                    current: view.snapshot.current ?? ({})
                    onShowCurrent: view.requestedHour = 0
                    onPicked: index => view.requestedHour = view.hours[index].time
                    onChooseDay: date => {
                        const first = view.periods.find(row => row.date === date);
                        view.requestedHour = first?.time ?? 0;
                        pages.select(1);
                    }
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
                    Layout.leftMargin: view.page === 0 ? 20 : 0
                    Layout.rightMargin: Layout.leftMargin
                    visible: view.page < 2 && view.snapshot.configured === true
                    Item { Layout.fillWidth: true; visible: !updated.visible }
                    Label {
                        id: updated
                        objectName: "weatherUpdated"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: text.length > 0
                        text: !view.hasForecast || view.saved ? ""
                            : view.updateTime ? qsTr("Forecast updated %1").arg(view.updateTime)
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
