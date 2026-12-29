pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/weather" as Weather

TestCase {
    id: test
    name: "WeatherApplication"
    when: windowShown

    readonly property var city: ({id: "fl", label: "Orlando, Florida", zone: "America/New_York", lat: 28.5, lon: -81.4})
    readonly property var secondCity: ({id: "ok", label: "Orlando, Oklahoma", zone: "America/Chicago", lat: 36.1, lon: -97.3})
    function forecast() {
        const hours = [];
        for (let i = 0; i < 30; ++i) {
            const hour = (i + 14) % 24;
            hours.push({
                date: i < 10 ? "2026-07-12" : "2026-07-13", timeLabel: (hour < 10 ? "0" : "") + hour + ":00",
                time: 1783879200 + i * 3600, temp: 29 - i / 2, feels: 32 - i / 2, humidity: 68,
                interval: i === 22 ? 6 : 1, wind: 18, direction: 100, gust: 31, dew: 18,
                pressure: 1018, precip: i === 3 ? 5 : 0, probability: i === 3 ? 76 : 0, isDay: hour < 20 && hour > 5,
                icon: i === 3 ? "rain" : "partly-cloudy", condition: i === 3 ? "Showers" : "Partly cloudy"
            });
        }
        return {configured: true, provider: "met", units: "metric", paused: false, stale: false,
            place: city, places: [city], current: hours[0], hourly: hours, updatedLabel: "14:00",
            daily: [{date: "2026-07-12", high: 31, low: 18, partial: true, condition: "Partly cloudy",
                icon: "partly-cloudy", sunrise: 372, sunset: 1203, moonPhase: "New moon", illumination: 0},
                {date: "2026-07-13", high: 24, low: 15, condition: "Clear", icon: "clear", precip: 0, probability: 0}]};
    }

    Component {
        id: application
        ApplicationWindow {
            width: 920
            height: 650
            visible: true
            color: ShellTheme.canvas
            palette: ShellPalette {}
            property alias app: app
            property alias service: weather
            property alias map: map
            QtObject {
                id: map
                property var state: ({})
                property int requests: 0
                property int resets: 0
                function request() { ++requests; }
                function clear() { ++resets; }
            }
            QtObject {
                id: weather
                property var state: test.forecast()
                property bool busy: false
                property bool available: true
                property string error: ""
                property int refreshes: 0
                property int credits: 0
                property int clearances: 0
                property int lookups: 0
                property var writes: []
                property var watches: []
                property var outlookWatches: []
                property var requests: []
                function explore(kind) { requests.push(kind); }
                function watchOutlook(enabled, notify) {
                    outlookWatches.push({enabled, notify});
                    state = Object.assign({}, state, {outlook: Object.assign({}, state.outlook, {enabled, notify})});
                }
                function watchAlerts(enabled, notify) {
                    watches.push({enabled, notify});
                    state = Object.assign({}, state, {alerts: Object.assign({}, state.alerts, {enabled, notify})});
                }
                signal configurationFinished(bool ok)
                signal located(var place, string error)
                function locate() { ++lookups; }
                function clearCache() { ++clearances; }
                function removePlace(id) {
                    const places = state.places.filter(place => place.id !== id);
                    state = places.length ? Object.assign({}, state, {places, place: places[0]}) : {configured: false};
                }
                function movePlace(id, offset) {
                    const places = state.places.slice();
                    const index = places.findIndex(place => place.id === id);
                    const [place] = places.splice(index, 1);
                    places.splice(index + offset, 0, place);
                    state = Object.assign({}, state, {places});
                }
                function refresh() { ++refreshes; }
                function setPaused(value) { state = Object.assign({}, state, {paused: value}); }
                function openSource() { ++credits; }
                function search(term) { return term === "or" ? [test.city] : []; }
                function place(lat, lon) { return {label: "Custom place", lat, lon, zone: "UTC"}; }
                function configure(place, provider, units) { writes.push({place, provider, units}); }
            }
            Weather.WeatherView {
                id: app
                anchors.fill: parent
                weather: weather
                mapEngine: map
            }
        }
    }

    function open(properties = {}) {
        const win = createTemporaryObject(application, null, properties);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        waitForRendering(win.app);
        return win;
    }

    function item(win, suffix) {
        const result = findChild(win.app, "weather" + suffix);
        verify(result, suffix);
        return result;
    }

    function test_liveAndSelectedHour() {
        const win = open({height: 800});
        const sky = item(win, "Sky");
        compare(sky.condition, "partly-cloudy");
        compare(sky.phase, "day");
        compare(item(win, "Temperature").text, WeatherFormat.temperature(29, "metric", true));
        compare(item(win, "Hours").count, 23);
        compare(item(win, "Precipitation").value, WeatherFormat.percent(0));
        mouseClick(item(win, "Hour3"));
        compare(win.app.selected, 3);
        compare(sky.condition, "rain");
        compare(item(win, "Condition").text, "Showers");
        compare(item(win, "Precipitation").value, WeatherFormat.percent(76));
        keyClick(Qt.Key_Right);
        compare(win.app.selected, 4);
        keyClick(Qt.Key_End);
        compare(win.app.selected, 22);
        compare(sky.condition, "partly-cloudy");
        compare(sky.sunrise, -1);
        verify(item(win, "Range").text.includes(WeatherFormat.temperature(24, "metric")));
        keyClick(Qt.Key_Escape);
        compare(win.app.requestedHour, 0);
        win.app.requestedHour = win.service.state.hourly[3].time;
        tryCompare(win.app, "selected", 3);
        waitForRendering(win.app);
        mouseClick(item(win, "Now"));
        compare(win.app.selected, -1);
        compare(sky.condition, "partly-cloudy");
        mouseClick(item(win, "Source"));
        compare(win.service.credits, 1);
    }

    function test_stableForecastTargets() {
        const win = open({width: 944, height: 622});
        const now = item(win, "Now");
        const sky = item(win, "Sky");
        const hour = item(win, "Hour3");
        const day = item(win, "WeekDay0");
        function positions() {
            return [sky.mapToItem(win.app, 0, sky.height).y,
                hour.mapToItem(win.app, 0, 0).y, day.mapToItem(win.app, 0, 0).y];
        }
        verify(!now.enabled);
        const current = positions();
        mouseClick(hour);
        waitForRendering(win.app);
        verify(now.enabled);
        compare(positions(), current);
        const zone = ShellTime.formatter.formatTimeZone(city.zone, new Date(win.app.reading.time * 1000));
        verify(zone.length > 0);
        const caption = item(win, "SelectedTime").text;
        verify(caption.includes(zone));
        verify(!caption.includes(city.zone));
        mouseClick(now);
        waitForRendering(win.app);
        verify(!now.enabled);
        compare(positions(), current);
    }

    function test_contrastForecastInsets() {
        ControlMetrics.active = true;
        ControlMetrics.contrastPreference = Qt.HighContrast;
        try {
            const win = open({width: 944, height: 622});
            const state = forecast();
            state.place = Object.assign({}, city, {name: "Orlando, Orange County, Florida, United States"});
            state.units = "imperial";
            state.daily[0].low = -32;
            state.daily[0].high = 42;
            win.font.pixelSize = 19;
            win.service.state = state;
            const day = item(win, "WeekDay0");
            const name = item(win, "WeekName0");
            const low = item(win, "WeekLow0");
            const high = item(win, "WeekHigh0");
            day.forceActiveFocus(Qt.TabFocusReason);
            tryCompare(day, "visualFocus", true);
            compare(low.text, WeatherFormat.temperature(-32, "imperial"));
            compare(high.text, WeatherFormat.temperature(42, "imperial"));
            for (const width of [944, 380]) {
                win.width = width;
                waitForRendering(win.app);
                verify(name.mapToItem(day, 0, 0).x >= 10);
                verify(day.width - high.mapToItem(day, high.width, 0).x >= 10);
                for (const label of [name, low, high, item(win, "PlaceName")]) {
                    verify(label.paintedWidth <= label.width + 1, label.text);
                    verify(!label.truncated);
                }
                verify(name.font.pixelSize >= 19);
            }
        } finally {
            ControlMetrics.contrastPreference = Qt.binding(() => ControlMetrics.systemContrast);
        }
    }

    function test_skyTime_data() {
        return [
            {tag: "local sunrise", reading: {minutes: 377, isDay: true}, phase: "sunrise"},
            {tag: "local sunset", reading: {timeLabel: "20:00", isDay: false}, phase: "sunset"},
            {tag: "no provider flag", reading: {minutes: 45}, phase: "night"},
            {tag: "provider day", reading: {isDay: true}, phase: "day"},
            {tag: "provider night", reading: {isDay: false}, phase: "night"},
            {tag: "no clock", reading: {timeLabel: "25:72"}, phase: "unknown"},
            {tag: "polar night", reading: {minutes: 720}, polarNight: true, phase: "night"},
            {tag: "polar day", reading: {minutes: 0}, polarDay: true, phase: "day"}
        ];
    }
    function test_skyTime(data) {
        const win = open();
        const sky = item(win, "Sky");
        const state = forecast();
        state.current = Object.assign({date: state.daily[0].date, temp: 10, icon: "rain"}, data.reading);
        state.daily[0].polarDay = !!data.polarDay;
        state.daily[0].polarNight = !!data.polarNight;
        state.offline = true;
        state.stale = true;
        win.service.state = state;
        tryCompare(sky, "phase", data.phase);
        compare(sky.neutral, data.phase === "unknown");
        verify(sky.rain);
        verify(item(win, "Notice").text.includes("Offline"));
        compare(win.service.requests.length, 0);
        compare(win.service.refreshes, 0);
    }

    function test_skyFollowsForecastIndependentlyOfTheme() {
        const win = open();
        const sky = item(win, "Sky");
        const state = forecast();
        ControlMetrics.active = true;
        try {
            for (const mode of ["light", "dark"]) {
                ShellTheme.previewMode = mode;
                ControlMetrics.contrastPreference = 0;
                for (const [icon, property] of [["clear", "fair"], ["partly-cloudy", "fair"],
                     ["cloudy", "cloudy"], ["rain", "rain"], ["storm", "storm"],
                     ["snow", "snow"], ["sleet", "snow"], ["fog", "fog"], ["mist", "fog"]]) {
                    win.service.state = Object.assign({}, state, {current: {icon, temp: 0, isDay: false}});
                    compare(sky.phase, "night");
                    verify(sky[property], icon);
                    verify(!sky.neutral);
                }
                ControlMetrics.contrastPreference = Qt.HighContrast;
                compare(sky.color, ShellTheme.canvas);
                compare(sky.ink, ShellTheme.onSurface);
            }
        } finally {
            ShellTheme.previewMode = "";
            ControlMetrics.contrastPreference = Qt.binding(() => ControlMetrics.systemContrast);
        }
    }

    function test_menuOpensAlternateViews() {
        const win = open({width: 380, height: 390});
        mouseClick(item(win, "Menu"));
        const menu = item(win, "Views");
        tryCompare(menu, "opened", true);
        compare(menu.count, 6);
        mouseClick(menu.itemAt(5));
        tryCompare(win.app, "page", 5);
        verify(item(win, "Explore").visible);
    }

    function test_weekOpensDetailedForecast() {
        const win = open({width: 944, height: 622});
        mouseClick(item(win, "WeekDay1"));
        tryCompare(win.app, "page", 1);
        compare(win.app.reading.date, win.service.state.daily[1].date);
        item(win, "Pages").select(0);
        verify(item(win, "Now").visible);
        mouseClick(item(win, "Now"));
        compare(win.app.requestedHour, 0);
    }

    function test_exploreOnDemand() {
        const win = open({width: 380, height: 390});
        item(win, "Pages").select(5);
        const picker = item(win, "ExploreKind");
        const load = item(win, "ExploreLoad");
        verify(!item(win, "Marine").visible);
        verify(!item(win, "Tides").visible);
        compare(win.service.requests.length, 0);
        load.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(win.service.requests[0], "history");
        const updated = win.service.state.current.time;
        const explore = {history: {updated, period: "July 12", items: [{year: 2025, high: 28, low: 0}]},
            marine: {error: "No ocean nearby."}, tides: {busy: true},
            storms: {updated, items: []}};
        win.service.state = Object.assign({}, forecast(), {explore});
        verify(item(win, "History").visible);
        verify(item(win, "Year0").text.includes(WeatherFormat.unknown));
        picker.select(1);
        compare(item(win, "ExploreError").text, explore.marine.error);
        picker.select(2);
        verify(!load.enabled);
        picker.select(3);
        verify(item(win, "ExploreEmpty").visible);
        compare(win.service.requests.length, 1);
        load.click();
        compare(win.service.requests[1], "storms");
        const result = {
            marine: {updated, time: updated, waveHeight: 0.3048, wavePeriod: 2, waveDirection: 0, seaTemperature: 10},
            tides: {updated, station: "Station", distance: 18.5, datum: "MLLW", items: [{high: false, height: -0.3, time: updated}]},
            storms: {updated, items: [{name: "Example", classification: "Synthetic storm", latitude: 28, longitude: -81,
                url: "https://www.nhc.noaa.gov.test/unsafe", wind: 45, pressure: 1002, time: updated}]}
        };
        win.service.state = Object.assign({}, forecast(), {units: "imperial", explore: result});
        verify(!item(win, "Advisory0").visible);
        verify(item(win, "Storm0").title.includes("Example"));
        verify(item(win, "Explore").officialUrl("https://www.nhc.noaa.gov/text/example.shtml"));
        picker.select(1);
        verify(item(win, "Marine").facts[0].value.includes("ft"));
        compare(item(win, "Marine").facts.length, 4);
        picker.select(2);
        verify(item(win, "Tides").description.includes("MLLW"));
        verify(item(win, "Tide0").text.includes("Low tide"));
        waitForRendering(win.app);
        verify(item(win, "Tide0").mapToItem(win.app, item(win, "Tide0").width, 0).x <= win.width);
    }

    function test_outlook() {
        const win = open({width: 380, height: 440});
        item(win, "Pages").select(4);
        const enable = item(win, "EnableOutlook");
        verify(!enable.checked);
        verify(!item(win, "Air").visible);
        compare(win.service.outlookWatches.length, 0);
        win.service.error = "Unable to update preferences.";
        verify(item(win, "Notice").visible);
        compare(item(win, "Notice").text, win.service.error);
        win.service.error = "";
        enable.click();
        compare(win.service.outlookWatches[0], {enabled: true, notify: false});
        const time = win.service.state.current.time;
        const current = {time, us: 0, eu: 12, pm25: 15};
        const outlook = {
            enabled: true, notify: false, rain: {supported: true, interval: 15, updated: time, stale: false,
                periods: [{time, end: time + 900, mm: 0}, {time: time + 900, end: time + 1800, mm: 12}]},
            air: {current, hourly: [current, {time: time + 3600, eu: 25, pollen: {birch: 0, alder: 10}}], updated: time}
        };
        win.service.state = Object.assign({}, forecast(), {outlook});
        verify(item(win, "ShortRange").visible);
        compare(item(win, "Air").facts[0].value, (0).toLocaleString(Qt.locale(), "f", 0));
        compare(item(win, "Pollutants").facts.length, 1);
        verify(!item(win, "Pollen").visible);
        item(win, "RainNotifications").click();
        compare(win.service.outlookWatches[1], {enabled: true, notify: true});
        item(win, "AirTime").activated(1);
        compare(win.app.requestedHour, time + 3600);
        verify(!item(win, "Pollutants").visible);
        compare(item(win, "Pollen").facts.length, 2);
        waitForRendering(win.app);
        for (const suffix of ["ShortRange", "Pollutants", "Pollen", "AirTime", "AirNow"]) {
            const control = item(win, suffix);
            verify(control.mapToItem(win.app, control.width, 0).x <= win.width, suffix);
        }
        win.app.requestedHour = time + 7200;
        verify(item(win, "MissingAir").visible);
        item(win, "AirNow").click();
        compare(win.app.requestedHour, 0);
        enable.click();
        compare(win.service.outlookWatches[2], {enabled: false, notify: false});
    }

    function test_mapOnDemand() {
        const win = open();
        const hour = win.service.state.hourly[3].time;
        win.app.requestedHour = hour;
        item(win, "Pages").select(1);
        item(win, "Pages").select(3);
        const map = item(win, "Map");
        compare(map.selectedTime, hour);
        compare(win.map.requests, 0);
        const resets = win.map.resets;
        keyClick(Qt.Key_Escape);
        tryCompare(win.app, "page", 1);
        compare(win.app.requestedHour, hour);
        tryVerify(() => win.map.resets > resets);
        compare(win.map.requests, 0);
    }

    function test_watchAndReadAlerts() {
        const win = open({width: 380, height: 390});
        item(win, "Pages").select(2);
        const watch = item(win, "Watch");
        verify(!watch.visible);
        win.service.state = Object.assign({}, forecast(), {alerts: {supported: true, enabled: false}});
        verify(watch.visible);
        verify(!watch.checked);
        compare(win.service.watches.length, 0);
        watch.click();
        compare(win.service.watches[0], {enabled: true, notify: false});
        const notify = item(win, "AlertNotifications");
        verify(notify.visible);
        notify.click();
        compare(win.service.watches[1], {enabled: true, notify: true});
        const status = item(win, "AlertStatus");
        verify(status.text.includes("unavailable"));
        win.service.state = Object.assign({}, forecast(), {alerts: {supported: true, enabled: true, updated: 1783879200, items: []}});
        verify(status.text.includes("No active"));
        win.service.state = Object.assign({}, forecast(), {alerts: {supported: true, enabled: true, updated: 1783879200, items: [], stale: true}});
        verify(status.text.includes("unavailable"));
        item(win, "Pages").select(0);
        const notice = {id: "nws-1", event: "Test warning", severity: "Severe", sender: "NWS",
            onset: 1783899200, sent: 1783879100, expires: 1783880200, ends: 1783899800,
            headline: "Synthetic alert", area: "Test area", instruction: "Test only\nKeep this text unchanged.",
            description: "<img src='unsafe'>\n" + "Sample ".repeat(600),
            link: "https://api.weather.gov/alerts/urn:oid:nws-1"};
        win.service.state = Object.assign({}, forecast(), {alerts: {supported: true, enabled: true, updated: 1783879200, items: [notice]}});
        const banner = item(win, "AlertBanner");
        verify(banner.visible);
        verify(banner.text.includes(notice.event));
        banner.click();
        const read = item(win, "ReadAlert0");
        read.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        const details = item(win, "AlertDescription0");
        verify(details.visible);
        compare(details.textFormat, Text.PlainText);
        compare(details.text, notice.description);
        compare(item(win, "AlertInstructions0").text, notice.instruction);
        waitForRendering(win.app);
        verify(details.height > win.height);
        verify(details.mapToItem(win.app, details.width, 0).x <= win.width);
        keyClick(Qt.Key_Tab);
        tryCompare(item(win, "AlertLink0"), "activeFocus", true);
        const page = item(win, "Alerts");
        verify(item(win, "AlertLink0").visible);
        for (const link of ["http://api.weather.gov/a", "https://api.weather.gov@elsewhere.org/a",
                            "https://api.weather.gov.test/a", "file:///tmp/test", "https://api.weather.gov/ a"])
            verify(!page.officialUrl(link));
        item(win, "Watch").click();
        compare(win.service.watches[2], {enabled: false, notify: false});
        verify(!item(win, "AlertNotifications").visible);
    }

    function test_forecastAndGraph() {
        const win = open({height: 800});
        item(win, "Pages").select(1);
        waitForRendering(win.app);
        const graph = item(win, "Graph");
        const plot = item(win, "Plot");
        compare(graph.rows.length, 10);
        verify(item(win, "Sun").text.includes(ShellTime.formatMinutes(372)));
        verify(item(win, "Moon").text.includes("0%"));
        compare(graph.key, "temp");
        mousePress(plot, 2, 20);
        mouseMove(plot, plot.width - 1, 21);
        mouseRelease(plot, plot.width - 1, 21);
        compare(win.app.requestedHour, win.service.state.hourly[9].time);
        keyClick(Qt.Key_Left);
        compare(graph.current, 8);
        keyClick(Qt.Key_Home);
        compare(graph.current, 0);
        item(win, "Metric").activated(graph.choices.findIndex(choice => choice.key === "probability"));
        compare(graph.key, "probability");
        compare(item(win, "GraphValue").text, "0%");
        graph.select(3);
        compare(item(win, "GraphValue").text, "76%");
        mouseClick(item(win, "Day1"));
        compare(graph.rows.length, 20);
        compare(graph.sample.date, "2026-07-13");
        verify(item(win, "Summary").text.includes("0%"));
        graph.select(12);
        compare(graph.sample.interval, 6);
        verify(item(win, "GraphCaption").text.includes("6 hours"));
        item(win, "Pages").select(0);
        compare(item(win, "Temperature").text, WeatherFormat.temperature(18, "metric", true));
        verify(item(win, "Now").visible);
    }

    function test_sparsePolarDay() {
        const win = open();
        const state = forecast();
        state.units = "imperial";
        state.daily[0] = {date: state.daily[0].date, polarDay: true};
        state.hourly = [state.hourly[0], state.hourly[3]];
        state.hourly[1].uvClearSky = 6.5;
        state.hourly[1].snow = 2.54;
        win.service.state = state;
        item(win, "Pages").select(1);
        const graph = item(win, "Graph");
        verify(item(win, "Sun").text.includes("above"));
        verify(!item(win, "Moon").visible);
        verify(!graph.choices.some(item => item.key === "uv"));
        graph.preference = "uvClearSky";
        compare(item(win, "GraphValue").text, WeatherFormat.unknown);
        graph.select(1);
        compare(item(win, "GraphValue").text, (6.5).toLocaleString(Qt.locale(), "f", 1));
        graph.preference = "snow";
        verify(item(win, "GraphValue").text.includes((1).toLocaleString(Qt.locale(), "f", 2)));
        win.service.state = {configured: true, place: city};
        waitForRendering(win.app);
        verify(!win.app.detailed);
    }

    function test_repeatedHour() {
        const win = open();
        const state = forecast();
        state.hourly[0].timeLabel = "01:00";
        state.hourly[0].abbreviation = "EDT";
        state.hourly[1].timeLabel = "01:00";
        state.hourly[1].abbreviation = "EST";
        win.service.state = state;
        item(win, "Pages").select(1);
        const caption = item(win, "GraphCaption");
        verify(caption.text.includes("EDT"));
        item(win, "Graph").select(1);
        verify(caption.text.includes("EST"));
        compare(win.app.requestedHour, state.hourly[1].time);
    }

    function test_missingForecastRecovery() {
        const win = open();
        const retry = item(win, "Retry");
        const updated = item(win, "Updated");
        const state = Object.assign({}, forecast(), {current: {}, hourly: [], daily: []});
        win.service.state = state;
        verify(item(win, "Notice").text.includes("No forecast available"));
        compare(updated.text, "");
        verify(!updated.visible);
        verify(item(win, "Source").visible);
        verify(retry.visible);
        waitForRendering(win.app);
        mouseClick(retry);
        compare(win.service.refreshes, 1);
        win.service.busy = true;
        verify(!retry.visible);
        win.service.busy = false;
        for (const flag of ["paused", "offline"]) {
            win.service.state = Object.assign({}, state, {[flag]: true});
            verify(!retry.visible);
        }
        win.service.state = Object.assign({}, state, {current: {temp: 0}});
        verify(!retry.visible);
        verify(item(win, "Sky").neutral);
        compare(item(win, "Temperature").text, WeatherFormat.temperature(0, "metric", true));
        verify(updated.visible);
        verify(updated.text.includes(WeatherFormat.hour({timeLabel: state.updatedLabel})));
    }

    function test_savedForecastNotice() {
        const win = open();
        const notice = item(win, "Notice");
        const state = Object.assign({}, forecast(), {offline: true, stale: true});
        win.service.state = state;
        const time = WeatherFormat.hour({timeLabel: state.updatedLabel});
        verify(notice.text.includes("Offline"));
        compare(notice.text.split("Older forecast").length, 2);
        compare(notice.text.split(time).length, 2);
        verify(!item(win, "Updated").visible);
        win.service.state = Object.assign({}, state, {offline: false, paused: true,
            updatedDate: "2026-07-12", updatedTime: "13:59"});
        verify(notice.text.includes("Updates paused"));
        verify(notice.text.includes(WeatherFormat.date({date: "2026-07-12"})));
        verify(notice.text.includes(WeatherFormat.hour({timeLabel: "13:59"})));
        win.service.state = Object.assign({}, state, {updated: 0});
        verify(!notice.text.includes(time));
        verify(!notice.text.includes(WeatherFormat.unknown));
        win.service.state = Object.assign({}, state, {stale: false, updatedLabel: ""});
        verify(notice.text.includes("Saved forecast"));
        verify(!notice.text.includes(time));
    }

    function test_unavailableAndStale() {
        const win = open();
        mouseClick(item(win, "Refresh"));
        compare(win.service.refreshes, 1);
        win.service.busy = true;
        verify(!item(win, "Refresh").enabled);
        win.service.busy = false;
        win.service.state = Object.assign({}, win.service.state, {offline: true});
        verify(item(win, "Notice").text.includes("Offline"));
        win.service.error = "<b>Connection failed</b>";
        win.service.state = Object.assign({}, win.service.state, {stale: true, current: {temp: 0}});
        verify(item(win, "Sky").neutral);
        verify(item(win, "Notice").text.includes(win.service.error));
        compare(item(win, "Notice").textFormat, Text.PlainText);
        compare(item(win, "Humidity").value, WeatherFormat.unknown);
        compare(item(win, "Wind").value, WeatherFormat.unknown);
        win.service.available = false;
        win.service.state = {};
        verify(!item(win, "Conditions").visible);
        verify(!win.app.setup);
        win.service.available = true;
        tryVerify(() => win.app.setup);
    }

    function test_setupAndSaveFailure_data() {
        return [{tag: "first-run", error: ""}, {tag: "unreadable", error: "Saved settings unavailable."}];
    }

    function test_setupAndSaveFailure(data) {
        const win = open();
        win.service.error = data.error;
        win.service.state = {configured: false};
        if (data.error)
            compare(item(win, "Problem").text, data.error);
        const query = item(win, "City");
        verify(!item(win, "Apply").enabled);
        query.forceActiveFocus();
        keyClick(Qt.Key_O);
        keyClick(Qt.Key_R);
        compare(item(win, "Matches").count, 1);
        keyClick(Qt.Key_Return);
        compare(item(win, "Chosen").text, city.label);
        item(win, "Provider").select(1);
        item(win, "Units").select(1);
        verify(item(win, "Disclosure").text.includes("Open-Meteo"));
        compare(win.service.writes.length, 0);
        mouseClick(item(win, "Apply"));
        compare(win.service.writes.length, 1);
        compare(win.service.writes[0].place.id, "fl");
        compare(win.service.writes[0].provider, "openmeteo");
        compare(win.service.writes[0].units, "imperial");
        verify(!item(win, "Apply").enabled);
        win.service.configurationFinished(false);
        verify(item(win, "Problem").visible);
        verify(item(win, "Apply").enabled);
        compare(item(win, "Chosen").text, city.label);
    }

    function test_settingsBeforeFirstSnapshot() {
        const win = open();
        win.service.available = false;
        win.service.state = {};
        win.app.settingsOpen = true;
        verify(!item(win, "Apply").enabled);
        win.service.state = {configured: false, provider: "met", units: "imperial"};
        win.service.available = true;
        compare(item(win, "Units").currentIndex, 1);
        win.service.state = forecast();
        compare(item(win, "Chosen").text, city.label);
        verify(item(win, "Apply").enabled);
        item(win, "Latitude").text = "10";
        win.service.state = Object.assign({}, forecast(), {stale: true});
        compare(item(win, "Latitude").text, "10");
    }

    function test_manualPauseAndForget() {
        const win = open();
        mouseClick(item(win, "Settings"));
        const apply = item(win, "Apply");
        item(win, "LocationMode").select(1);
        verify(!apply.enabled);
        item(win, "Latitude").text = "91";
        item(win, "Longitude").text = "-81.5";
        verify(!apply.enabled);
        item(win, "Latitude").text = "28,5";
        verify(apply.enabled);
        mouseClick(apply);
        compare(win.service.writes[0].place.lat, 28.5);
        compare(win.service.writes[0].place.lon, -81.5);
        win.service.configurationFinished(true);
        verify(!win.app.settingsOpen);
        mouseClick(item(win, "Settings"));
        waitForRendering(win.app);
        mouseClick(item(win, "Pause"));
        verify(win.service.state.paused);
        waitForRendering(win.app);
        mouseClick(item(win, "Remove0"));
        mouseClick(item(win, "Cancel"));
        verify(win.service.state.configured);
        mouseClick(item(win, "Remove0"));
        mouseClick(item(win, "Apply"));
        verify(!win.service.state.configured);
        verify(!item(win, "Apply").enabled);
    }

    function test_oneTimeLocationRequiresConsentAndApply() {
        const win = open();
        win.service.state = {configured: false};
        const apply = item(win, "Apply");
        const locate = item(win, "Locate");
        mouseClick(locate);
        compare(win.service.lookups, 0);
        mouseClick(item(win, "Cancel"));
        compare(win.service.lookups, 0);
        mouseClick(locate);
        mouseClick(apply);
        compare(win.service.lookups, 1);
        win.service.located({}, "Access denied");
        compare(item(win, "Problem").text, "Access denied");
        verify(!apply.enabled);
        mouseClick(locate);
        mouseClick(apply);
        mouseClick(item(win, "Cancel"));
        win.service.located(city, "");
        verify(!apply.enabled);
        mouseClick(locate);
        mouseClick(apply);
        win.service.located(secondCity, "");
        compare(item(win, "Chosen").text, secondCity.label);
        compare(win.service.writes.length, 0);
        mouseClick(apply);
        compare(win.service.writes[0].place.id, secondCity.id);
    }

    function test_switchReorderAndClear() {
        const win = open();
        win.service.state = Object.assign({}, forecast(), {places: [city, secondCity]});
        const picker = item(win, "Switch");
        compare(picker.currentIndex, 0);
        picker.activated(1);
        compare(win.service.writes[0].place.id, secondCity.id);
        win.service.configurationFinished(false);
        compare(picker.currentIndex, 0);
        mouseClick(item(win, "Settings"));
        verify(!item(win, "Up0").enabled);
        item(win, "Down0").click();
        compare(win.service.state.places[0].id, secondCity.id);
        item(win, "Saved0").click();
        compare(item(win, "Chosen").text, secondCity.label);
        item(win, "Remove0").click();
        verify(item(win, "Confirmation").text.includes(secondCity.label));
        mouseClick(item(win, "Apply"));
        compare(win.service.state.places.length, 1);
        compare(item(win, "Chosen").text, city.label);
        item(win, "Clear").click();
        compare(win.service.clearances, 0);
        mouseClick(item(win, "Apply"));
        compare(win.service.clearances, 1);
        compare(win.service.state.place.id, city.id);
    }

    function test_layout_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_layout(data) {
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const win = open({width: 380, height: 390});
        for (const width of [380, 572, 680, 1024]) {
            win.width = width;
            waitForRendering(win.app);
            for (const suffix of ["Conditions", "Temperature", "Precipitation", "Hourly", "Refresh", "Settings"]) {
                const control = item(win, suffix);
                const pos = control.mapToItem(win.app, 0, 0);
                verify(pos.x >= 0 && pos.x + control.width <= win.width, data.tag + suffix);
            }
        }
        item(win, "Pages").select(1);
        for (const width of [1024, 560, 380]) {
            win.width = width;
            waitForRendering(win.app);
            for (const suffix of ["Daily", "Graph", "Plot", "GraphValue", "Sun", "Moon"]) {
                const control = item(win, suffix);
                const pos = control.mapToItem(win.app, 0, 0);
                verify(pos.x >= 0 && pos.x + control.width <= win.width, data.tag + suffix);
            }
        }
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
}
