pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/weather" as Weather

TestCase {
    id: test
    name: "WeatherMap"
    when: windowShown

    readonly property var place: ({name: "Orlando", id: "fl", lat: 28.5, lon: -81.4})
    readonly property var snapshot: ({configured: true, place, units: "metric",
        hourly: [{time: 1735689600, temp: 20, condition: "Overcast"}]})
    Component {
        id: fixture
        ApplicationWindow {
            id: window
            width: 850
            height: 760
            visible: true
            color: ShellTheme.canvas
            property alias page: page
            property alias service: service
            property int closedCount: 0

            QtObject {
                id: service
                property var state: ({})
                property int requests: 0
                property var lastArea
                property string lastLayer
                function request(name, area, time) {
                    ++requests;
                    lastLayer = name;
                    lastArea = area;
                    const image = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=";
                    state = {times: [1735689600, 1735693200, 1735696800], frame: time || 1735689600,
                        image, legend: name === "radar" ? "" : image};
                }
                function clear() { state = {}; }
            }
            Weather.WeatherMap {
                id: page
                anchors.fill: parent
                engine: service
                snapshot: test.snapshot
                onClosed: ++window.closedCount
            }
        }
    }

    function test_contemporaryStormPositions() {
        const win = createTemporaryObject(fixture, null);
        const page = win.page;
        const service = win.service;
        const load = findChild(page, "mapConsent");
        tryVerify(() => load.visible && load.enabled);
        load.click();
        tryCompare(service, "requests", 1);
        verify(page.cityLabels.length >= 3 && page.cityLabels.length <= 8);
        verify(!page.cityLabels.some(city => city.name === place.name));
        const now = Math.floor(Date.now() / 1000);
        const storm = {time: now - 120, longitude: -80, latitude: 28, name: "<b>Storm</b>", wind: 88};
        const items = [storm, Object.assign({}, storm, {time: now - 13 * 3600}),
            Object.assign({}, storm, {longitude: 0}), Object.assign({}, storm, {latitude: undefined})];
        page.snapshot = Object.assign({}, snapshot, {explore: {storms: {items}}});
        service.state = Object.assign({}, service.state, {frame: now});
        compare(page.stormCenters.length, 1);
        const marker = findChild(page, "mapStorm0");
        verify(marker.visible && Math.abs(marker.x + marker.width / 2 - page.xFor(-80)) < 1);
        const note = findChild(page, "mapStormReport0");
        verify(note.text.includes("88 km/h"));
        compare(note.textFormat, Text.PlainText);
        service.state = Object.assign({}, service.state, {frame: now + 7200});
        compare(page.stormCenters.length, 0);
        service.state = Object.assign({}, service.state, {frame: now});
        page.now = now + 12 * 3600;
        compare(page.stormCenters.length, 0);
    }

    function test_areaAndConsent() {
        const win = createTemporaryObject(fixture, null);
        const page = win.page;
        const service = win.service;
        const map = findChild(page, "mapSurface");
        const load = findChild(page, "mapConsent");
        tryVerify(() => load.visible && load.enabled);
        win.width = 360;
        wait(310);
        compare(service.requests, 0);
        verify(map.width > 100 && map.width < win.width);
        verify(Math.abs(page.xFor(place.lon) - map.width / 2) < 1);
        verify(Math.abs(page.yFor(place.lat) - map.height / 2) < 1);
        load.click();
        tryCompare(service, "requests", 1);
        compare(service.lastLayer, "temperature");
        wait(310);
        compare(service.requests, 1);
        verify(page.imageCurrent && findChild(page, "mapLegend").visible);
        findChild(page, "mapZoomIn").click();
        findChild(page, "mapZoomIn").click();
        tryCompare(service, "requests", 2);
        compare(page.zoom, 4);
        compare(service.lastArea.north - service.lastArea.south, 2);
        page.pan(200, 200);
        compare(page.area.north, 90);
        compare(page.area.east, 180);
        findChild(page, "mapRecentre").click();
        compare(page.zoom, 2);
        compare(page.latitude, place.lat);
        const choice = findChild(page, "mapLayer");
        choice.currentIndex = 3;
        choice.activated(3);
        verify(load.visible && !page.imageCurrent);
        wait(330);
        compare(service.requests, 2);
        load.click();
        tryCompare(service, "lastLayer", "radar");
        page.snapshot = Object.assign({}, snapshot, {paused: true});
        verify(!page.active && !page.imageCurrent && !load.enabled);
        compare(service.state, {});
    }

    function test_timeAndClose() {
        const win = createTemporaryObject(fixture, null);
        const page = win.page;
        const service = win.service;
        page.selectedTime = 1735693200;
        const load = findChild(page, "mapConsent");
        tryCompare(load, "enabled", true);
        load.click();
        tryCompare(page, "index", 1);
        const play = findChild(page, "mapPlay");
        play.click();
        verify(page.playing);
        tryCompare(page, "index", 2);
        findChild(page, "mapNow").click();
        tryCompare(page, "index", 0);
        play.click();
        const count = service.requests;
        win.visible = false;
        tryCompare(page, "playing", false);
        compare(service.state, {});
        wait(1550);
        compare(service.requests, count);
        win.visible = true;
        tryVerify(() => load.visible && load.enabled);
        findChild(page, "mapBack").click();
        compare(win.closedCount, 1);
    }
}
