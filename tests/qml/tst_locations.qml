pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "LocationActions"
    when: windowShown

    Component {
        id: fixture
        ApplicationWindow {
            id: app
            visible: true
            width: 450
            height: 650
            property alias actions: actions
            property alias provider: backend.mapProvider
            property alias supported: backend.mapProviderSupported
            property bool succeed: true
            property string copied: ""
            property var opened: []
            property int writes: 0
            QtObject {
                id: backend
                property string mapProvider: "ask"
                property bool mapProviderSupported: true
                property bool busy: false
                signal mapProviderSaveFinished(bool ok)
                function setMapProvider(provider) {
                    app.writes++;
                    if (app.succeed)
                        mapProvider = provider;
                    mapProviderSaveFinished(app.succeed);
                }
                function resetMapProvider() { setMapProvider("ask"); }
                function canOpen(place) { return place.length > 0 && !place.includes("://"); }
                function open(provider, place, directions) {
                    app.opened.push([provider, place, directions]);
                    return true;
                }
                function copy(text) { app.copied = text; }
            }
            LocationActions {
                id: actions
                width: parent.width
                settings: backend
                maps: backend
                localAddress: true
                destination: "25 Main Street, Detroit"
            }
            Settings.MapSettings {
                width: parent.width
                anchors.top: actions.bottom
                settings: backend
            }
        }
    }

    Component {
        id: preferences
        ApplicationWindow {
            width: 660
            height: 520
            visible: true
            property alias page: page
            Settings.ComponentsPage {
                id: page
                anchors.fill: parent
                mapSettings: QtObject {
                    property string mapProvider: "google"
                    property bool mapProviderSupported: true
                    property bool busy: false
                    signal mapProviderSaveFinished(bool ok)
                    function setMapProvider(provider) { mapProviderSaveFinished(false); }
                }
            }
        }
    }

    function test_mapsRoute() {
        const window = createTemporaryObject(preferences, null);
        verify(window);
        waitForRendering(window.page);
        window.page.revealMaps();
        const target = control(window.page, "mapProvider");
        tryVerify(() => target.activeFocus);
        tryVerify(() => target.mapToItem(window.page, 0, 0).y + target.height <= window.page.height);
        compare(target.currentIndex, 2);
        target.activated(1);
        compare(target.currentIndex, 2);
        verify(target.enabled);
    }

    function control(app, name) {
        const item = findChild(app, name);
        verify(item, name);
        return item;
    }

    function test_sharedProvider() {
        const app = createTemporaryObject(fixture, null);
        verify(app);
        waitForRendering(app.contentItem);
        compare(app.opened.length, 0);
        control(app, "locationCopy").click();
        compare(app.copied, app.actions.destination);
        compare(app.writes, 0);
        app.actions.show(false);
        verify(!control(app, "locationOpen").enabled);
        control(app, "locationCancel").click();
        wait(10);
        compare(app.opened.length, 0);
        app.actions.show(true);
        control(app, "locationApple").click();
        control(app, "locationOpen").click();
        compare(app.provider, "apple");
        compare(app.opened, [["apple", app.actions.destination, true]]);
        wait(10);
        const setting = control(app, "mapProvider");
        compare(setting.currentIndex, 1);
        setting.activated(2);
        compare(app.actions.provider, "google");
        app.actions.show(false);
        compare(app.opened[1], ["google", app.actions.destination, false]);
        setting.activated(0);
        compare(app.provider, "ask");
        compare(app.writes, 3);
    }

    function test_oneUseAndFailure() {
        const app = createTemporaryObject(fixture, null);
        waitForRendering(app.contentItem);
        app.actions.show(false);
        control(app, "locationGoogle").click();
        control(app, "locationRemember").click();
        control(app, "locationOpen").click();
        compare(app.provider, "ask");
        compare(app.writes, 0);
        compare(app.opened.length, 1);
        wait(10);
        app.succeed = false;
        app.actions.show(false);
        control(app, "locationGoogle").click();
        control(app, "locationOpen").click();
        compare(app.opened.length, 1);
        compare(app.writes, 1);
        control(app, "locationOpen").click();
        compare(app.opened.length, 2);
        compare(app.writes, 1);
        compare(app.provider, "ask");
    }

    function test_invitationReview() {
        const app = createTemporaryObject(fixture, null);
        waitForRendering(app.contentItem);
        app.provider = "apple";
        app.actions.localAddress = false;
        app.actions.show(false);
        compare(app.opened.length, 0);
        control(app, "locationDestination").text = "Detroit";
        control(app, "locationOpen").click();
        compare(app.opened, [["apple", "Detroit", false]]);
        app.actions.destination = "https://example.test/meeting";
        app.actions.show(true);
        compare(app.opened.length, 1);
        verify(!control(app, "locationView").visible);
    }
}
