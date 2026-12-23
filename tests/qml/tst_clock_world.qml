pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/clock" as Clock

TestCase {
    id: test
    name: "ClockWorld"
    when: windowShown

    readonly property var london: ({id: "a", name: "London", label: "London, United Kingdom"})
    readonly property var delhi: ({id: "b", name: "New Delhi", label: "New Delhi, India"})
    Component {
        id: application
        ApplicationWindow {
            width: 880
            height: 630
            visible: true
            color: ShellTheme.canvas
            palette: ShellPalette {}
            property alias app: app
            property alias service: world
            property alias forecasts: forecasts

            QtObject {
                id: world
                property var cities: []
                property bool analog: false
                property bool showWeather: false
                property string error: ""
                function setAnalog(value) { analog = value; return true; }
                function setWeather(value) { showWeather = value; return true; }
                function search(query) {
                    return [test.london, test.delhi].filter(p => p.name.toLowerCase().includes(query.toLowerCase()));
                }
                function add(place) {
                    if (cities.some(p => p.id === place.id))
                        return false;
                    cities = cities.concat([place]);
                    return true;
                }
                function remove(index) { cities = cities.filter((_, n) => n !== index); }
                function move(index, delta) {
                    const next = cities.slice();
                    next.splice(index + delta, 0, ...next.splice(index, 1));
                    cities = next;
                }
                function reading(index, now) {
                    if (cities[index]?.id === "a")
                        return {minutes: 1200, days: 0, offset: 0, day: false, date: "2026-12-24", abbreviation: "GMT"};
                    return {minutes: 90, days: 1, offset: 330, day: true, date: "2026-12-25", abbreviation: "IST"};
                }
            }

            QtObject {
                id: forecasts
                property var cached: ({
                    b: {current: {temp: 18, icon: "clear", isDay: true, condition: "Clear"},
                        units: "metric", provider: "met", stale: true}
                })
                property int subscriptions: 0
                function subscribeCached() { ++subscriptions; }
                function unsubscribeCached() { --subscriptions; }
            }

            Clock.WorldPage {
                id: app
                anchors.fill: parent
                anchors.margins: 12
                world: world
                weather: forecasts
            }
        }
    }

    function open() {
        const win = createTemporaryObject(application, null);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        tryCompare(win.app, "width", win.width - 24);
        return win;
    }

    function item(win, suffix) {
        const result = findChild(win.app, "world" + suffix);
        verify(result, suffix);
        return result;
    }

    function test_searchAndReorder() {
        const win = open();
        const field = item(win, "Search");
        keyClick(Qt.Key_F, Qt.ControlModifier);
        tryCompare(field, "activeFocus", true);
        keyClick(Qt.Key_L);
        keyClick(Qt.Key_O);
        keyClick(Qt.Key_Return);
        compare(win.service.cities[0].name, "London");
        compare(field.text, "");
        field.text = "Del";
        item(win, "Add0").click();
        compare(item(win, "Time1").text, ShellTime.formatMinutes(90));
        verify(item(win, "Day1").text.includes("5 h 30 min"));
        verify(item(win, "Day1").text.includes("Tomorrow"));
        verify(!item(win, "Up0").enabled);
        verify(!item(win, "Down1").enabled);
        item(win, "Down0").click();
        compare(win.service.cities[0].name, "New Delhi");
        item(win, "Up1").click();
        item(win, "Remove1").click();
        compare(win.service.cities.length, 1);
        compare(win.service.cities[0].name, "London");
    }

    function test_weatherOnlyWhenOptedInAndVisible() {
        const win = open();
        win.service.cities = [london, delhi];
        compare(win.forecasts.subscriptions, 0);
        verify(!item(win, "Forecast1").visible);
        item(win, "Weather").click();
        tryCompare(win.forecasts, "subscriptions", 1);
        verify(!item(win, "Forecast0").visible);
        const forecast = item(win, "Forecast1");
        verify(forecast.visible);
        verify(forecast.text.includes("18°C") && forecast.text.includes("MET Norway") && forecast.text.includes("Out of date"));
        win.app.visible = false;
        tryCompare(win.forecasts, "subscriptions", 0);
        win.app.visible = true;
        tryCompare(win.forecasts, "subscriptions", 1);
        win.forecasts.cached = {};
        verify(!item(win, "Forecast1").visible);
        item(win, "Weather").click();
        tryCompare(win.forecasts, "subscriptions", 0);
    }

    function test_layout_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_layout(data) {
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        ControlMetrics.active = true;
        const win = open();
        win.service.cities = [london, delhi];
        verify(!item(win, "Face0").visible);
        item(win, "Analog").click();
        verify(item(win, "Face0").visible);
        for (const width of [380, 620, 880, 1200]) {
            win.width = width;
            waitForRendering(win.app);
            for (const suffix of ["Search", "Analog", "Weather", "Name0", "Time0", "Face0", "Remove1"]) {
                const control = item(win, suffix);
                const x = control.mapToItem(win.app, 0, 0).x;
                verify(x >= 0 && x + control.width <= win.app.width, suffix + " at " + width);
            }
        }
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
}
