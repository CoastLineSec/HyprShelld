pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "WeatherWidget"
    when: windowShown

    Component {
        id: fixture
        ApplicationWindow {
            id: output
            width: 400
            height: 440
            visible: true
            property string style: "simple"
            property alias button: trigger
            property alias panel: panel
            property alias client: client
            property int dismissed: 0

            QtObject {
                id: preferences
                property string controlStyle: output.style
                property string appearanceMode: "dark"
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: ""
                property bool available: false
            }
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Binding { target: ControlMetrics; property: "active"; value: true }
            Binding { target: ControlMetrics; property: "animationsEnabled"; value: false }
            QtObject {
                id: client
                property var state: ({})
                property bool busy: false
                property bool available: true
                property string error: ""
                property int refreshes: 0
                property int sources: 0
                property double launch: -1
                property string launchedPlace: ""
                property string refreshedPlace: ""
                function refreshPlace(placeId) { refreshedPlace = placeId; }
                function openPlace(placeId, hour) { launchedPlace = placeId; launch = hour; }
                function refresh() { ++refreshes; }
                function openApp(hour) { launch = hour; }
                function openSource() { ++sources; }
            }
            WeatherButton {
                id: trigger
                forecast: WeatherFormat.forecastFor(client.state, placeId)
            }
            WeatherPanel {
                id: panel
                y: 68
                weather: client
                pinnedPlace: trigger.placeId
                onDismissRequested: ++output.dismissed
            }
        }
    }

    function forecast() {
        const icons = ["clear", "partly-cloudy", "cloudy", "fog", "rain", "snow", "storm", "sleet"];
        const hourly = Array.from({length: 28}, (_, i) => ({
            time: 1735689600 + i * 3600, timeLabel: String(i % 24).padStart(2, "0") + ":00",
            temp: i, feels: i - 1, interval: 1, condition: "Clear", isDay: i > 5 && i < 19,
            icon: icons[i % icons.length], wind: 14, humidity: 53, direction: 285, probability: i
        }));
        return {configured: true, units: "metric", provider: "met", updated: 1735689600,
            place: {id: "oslo", name: "Oslo"}, current: hourly[0], hourly,
            daily: [{high: 12, low: -4, date: "2025-01-01"}]};
    }

    function test_formatting() {
        const missing = WeatherFormat.unknown;
        compare(WeatherFormat.temperature(undefined, "imperial"), missing);
        compare(WeatherFormat.temperature(null, "metric"), missing);
        compare(WeatherFormat.temperature(0, "imperial", true), "32°F");
        compare(WeatherFormat.temperature(-0.1, "metric"), "0°");
        compare(WeatherFormat.wind(16, "imperial"), "10 mph");
        compare(WeatherFormat.direction(360), "N");
        compare(WeatherFormat.direction(45), "NE");
        compare(WeatherFormat.percent(0), "0%");
        compare(WeatherFormat.precipitation(undefined, "metric"), missing);
        compare(WeatherFormat.hour({timeLabel: "01:00"}), ShellTime.formatMinutes(60));
        compare(WeatherFormat.hour({minutes: 0, timeLabel: "12 AM"}), ShellTime.formatMinutes(0));
        compare(WeatherFormat.source("met"), "MET Norway");
        compare(WeatherFormat.source("openmeteo"), "Open-Meteo");
    }

    function test_readout() {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        const defaults = WeatherWidgetSettings.defaults;
        verify(WeatherWidgetSettings.valid(defaults));
        for (const bad of [{display: "pressure"}, {showUnit: 1}, {stackAlignment: "bottom"}, {city: "Oslo"}])
            verify(!WeatherWidgetSettings.valid(Object.assign({}, defaults, bad)));
        compare(button.readout, WeatherFormat.unknown);
        win.client.state = forecast();
        compare(button.readout, "0°");
        const width = button.implicitWidth;
        const icon = findChild(button, "weatherFaceIcon");
        const value = findChild(button, "weatherFaceValue");
        for (const style of ["fluid", "precise", "structured", "simple"]) {
            win.style = style;
            for (const edge of ["left", "right", "bottom", "top"]) {
                button.edge = edge;
                button.displaySettings = defaults;
                compare(button.stackedReadout, button.vertical);
                compare(value.rotation, 0);
                if (!button.vertical)
                    compare(button.implicitWidth, width);
                button.displaySettings = Object.assign({}, defaults, {
                    layout: "stacked", display: "feels", showUnit: true, order: "value-first",
                    stackAlignment: "right", emphasis: "value"
                });
                verify(button.stackedReadout && icon.y > value.y);
                compare(value.horizontalAlignment, Text.AlignRight);
                compare(button.readout, WeatherFormat.temperature(-1, "metric", true));
                verify(button.summary.includes("Oslo"));
                button.displaySettings = Object.assign({}, defaults, {display: "icon"});
                verify(!value.visible && icon.visible);
            }
        }
        win.client.state = {};
        verify(!button.summary.includes("Oslo"));
    }

    function test_noLocationAndOffline() {
        const win = createTemporaryObject(fixture, null);
        const refresh = findChild(win.panel, "weatherRefresh");
        verify(!refresh.visible && !findChild(win.panel, "weatherSource").visible);
        compare(win.client.refreshes, 0);
        findChild(win.panel, "weatherOpen").click();
        compare(win.client.launch, 0);
        compare(win.dismissed, 1);
        win.client.state = Object.assign(forecast(), {stale: true});
        verify(win.button.summary.includes("Outdated"));
        win.client.available = false;
        verify(!refresh.enabled && win.panel.readings);
        win.client.available = true;
        win.client.state = Object.assign(forecast(), {paused: true});
        verify(!refresh.enabled && win.panel.status.includes("paused"));
        win.client.state = forecast();
        win.client.busy = true;
        verify(!refresh.enabled);
        win.client.busy = false;
        refresh.click();
        compare(win.client.refreshes, 1);
        win.client.error = "<b>Offline</b>";
        compare(findChild(win.panel, "weatherStatus").textFormat, Text.PlainText);
        compare(win.panel.status, win.client.error);
        findChild(win.panel, "weatherSource").click();
        compare(win.client.sources, 1);
        win.requestActivate();
        tryCompare(win, "active", true);
        win.panel.forceActiveFocus();
        tryCompare(win.panel, "activeFocus", true);
        keyClick(Qt.Key_Escape);
        tryCompare(win, "dismissed", 2);
    }

    function test_pinnedWidgetTracksOnlyItsSavedPlace() {
        const win = createTemporaryObject(fixture, null);
        const here = forecast();
        const there = forecast();
        there.place = {id: "c-0123456789abcdef0123", name: "Dublin"};
        there.current.temp = 9;
        here.places = [here.place, there.place];
        win.client.state = here;
        const id = there.place.id;
        win.button.displaySettings = Object.assign({}, WeatherWidgetSettings.defaults, {placeId: id});
        compare(win.button.readout, WeatherFormat.unknown);
        compare(win.panel.status, "Updating…");
        win.client.state = Object.assign({}, here, {pinned: {[id]: there}});
        compare(win.button.readout, "9°");
        compare(findChild(win.panel, "weatherPlace").text, "Dublin");
        win.client.busy = true;
        const refresh = findChild(win.panel, "weatherRefresh");
        verify(refresh.enabled);
        refresh.click();
        compare(win.client.refreshedPlace, id);
        compare(win.client.refreshes, 0);
        findChild(win.panel, "weatherHour1").click();
        compare(win.client.launchedPlace, id);
        compare(win.client.launch, there.hourly[1].time);
        win.client.state = Object.assign({}, here, {places: [here.place], pinned: {[id]: there}});
        verify(win.panel.status.includes("unavailable"));
        verify(!refresh.visible && !win.button.summary.includes("Dublin"));
        compare(win.button.readout, WeatherFormat.unknown);
        win.button.displaySettings = WeatherWidgetSettings.defaults;
        compare(win.button.readout, "0°");
        compare(findChild(win.panel, "weatherPlace").text, "Oslo");
    }

    function test_alerts() {
        const win = createTemporaryObject(fixture, null);
        const indicator = findChild(win.button, "weatherAlertIndicator");
        const badge = findChild(win.panel, "weatherAlerts");
        const active = {enabled: true, items: [{event: "<b>Flash Flood Warning</b>"}, {event: "Watch"}]};
        win.client.state = Object.assign(forecast(), {alerts: active});
        verify(indicator.visible && badge.visible);
        verify(badge.text.includes("+1") && win.button.summary.includes("Flash Flood Warning"));
        compare(badge.contentItem.textFormat, Text.PlainText);
        badge.click();
        compare(win.client.launch, 0);
        win.client.state = Object.assign(forecast(), {alerts: {enabled: true, stale: true, items: []}});
        verify(!indicator.visible && badge.visible);
        compare(badge.text, "Alerts unavailable");
        win.client.state = {};
        verify(!indicator.visible && !badge.visible && !win.button.summary.includes("Flash Flood"));
    }

    function test_hourly() {
        const win = createTemporaryObject(fixture, null);
        const panel = win.panel;
        const now = forecast();
        win.client.state = now;
        compare(panel.hours.length, 24);
        const later = findChild(panel, "weatherLater");
        const earlier = findChild(panel, "weatherEarlier");
        verify(!earlier.enabled);
        later.click();
        compare(panel.start, 4);
        win.client.state = forecast();
        compare(panel.start, 4);
        earlier.click();
        compare(panel.start, 0);
        for (let page = 1; page < 6; ++page)
            later.click();
        verify(!later.enabled);
        const last = findChild(panel, "weatherHour3");
        compare(last.modelData.time, now.hourly[23].time);
        last.click();
        compare(win.client.launch, now.hourly[23].time);
        compare(win.dismissed, 1);
        const next = forecast();
        next.hourly[6].interval = 6;
        next.hourly = next.hourly.slice(0, 7);
        win.client.state = next;
        compare(panel.hours.length, 6);
        compare(panel.start, 0);
        later.click();
        verify(!later.enabled);
        compare(findChild(panel, "weatherHour1").modelData.time, now.hourly[5].time);
        win.client.state = {};
        compare(panel.hours.length, 0);
        verify(!findChild(panel, "weatherHour0"));
    }
}
