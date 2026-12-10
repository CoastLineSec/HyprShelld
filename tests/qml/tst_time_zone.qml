pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "TimeZoneSettings"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            width: 720
            height: 1050
            visible: true
            readonly property alias service: service
            readonly property alias card: card
            QtObject {
                id: service
                property bool automaticAvailable: true
                property bool systemAvailable: true
                property bool busy: false
                property int revision: 0
                property string currentZone: "America/New_York"
                property string automaticStatus: "off"
                property bool automatic: false
                property string proposedZone: ""
                property bool hasLocation: false
                property real latitude: 42.4
                property real longitude: -76.5
                property string errorText: ""
                property var calls: []
                signal applied(string zoneId)
                function preview(id) {
                    const ny = id === currentZone;
                    return {id, city: ny ? "New York" : "Kathmandu", country: ny ? "United States" : "Nepal",
                        minuteOfDay: ny ? 480 : 1125, date: "Thursday, December 10, 2026",
                        offset: ny ? "UTC−05:00" : "UTC+05:45", hasCoordinates: true,
                        latitude: ny ? 40.7 : 27.7, longitude: ny ? -74 : 85.3,
                        season: ny ? "Standard time" : "No seasonal changes", nextChange: ""};
                }
                function search(text) { return text.toLowerCase() === "kath" ? [preview("Asia/Kathmandu")] : []; }
                function zoneAt(lat, lon) {
                    return {id: "Asia/Kathmandu", approximate: Math.abs(lat) < 1 && Math.abs(lon) < 1};
                }
                function applyZone(id) { calls.push(id); }
                function setAutomatic(enabled) { calls.push(enabled); }
                function retryLocation() { calls.push("retry"); }
                function refresh() { calls.push("refresh"); }
                function confirmDetectedZone() { calls.push("confirm"); }
            }

            TimeFormatter { id: clockFormat; hourCycle: "24h"; localeName: "en-US" }
            Settings.TimeZoneCard {
                id: card
                width: window.width - 32
                x: 16
                y: 10
                zones: service
                displayFormatter: clockFormat
                now: new Date(2026, 11, 10, 8)
            }
        }
    }

    function openWindow(width = 720) {
        const window = createTemporaryObject(fixture, testCase, {width});
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        waitForRendering(window.card);
        return window;
    }

    function test_previewIsNotAnApply() {
        const window = openWindow();
        const card = window.card;
        const zones = window.service;
        const map = findChild(card, "timeZoneMap");
        const apply = findChild(card, "applyTimeZone");
        const marker = findChild(card, "timeZoneMarker");
        const pin = findChild(card, "timeZonePin");
        verify(marker.visible && !pin.visible);
        const home = map.pointFor(40.7, -74);
        fuzzyCompare(marker.x + marker.width / 2, home.x, 0.1);
        mouseClick(map, map.width / 2, map.height / 2);
        tryCompare(card, "selection", "Asia/Kathmandu");
        verify(findChild(card, "timeZoneChangeSummary").text.includes("Nearest city"));
        compare(findChild(card, "timeZonePreviewTime").text, "18:45");
        compare(zones.calls, []);
        waitForPolish(card.contentItem);
        mouseClick(findChild(card, "cancelTimeZone"));
        verify(!card.previewing);
        compare(zones.calls, []);
        const search = findChild(card, "timeZoneSearch");
        search.forceActiveFocus();
        search.text = "missing";
        verify(findChild(card, "timeZoneNoMatches").visible);
        search.text = "kath";
        tryCompare(findChild(card, "timeZoneMatches"), "count", 1);
        keyClick(Qt.Key_Return);
        tryCompare(card, "selection", "Asia/Kathmandu");
        verify(!card.approximate);
        compare(zones.calls, []);
        zones.systemAvailable = false;
        verify(!apply.enabled);
        zones.systemAvailable = true;
        waitForPolish(card.contentItem);
        mouseClick(apply);
        compare(zones.calls, ["Asia/Kathmandu"]);
        zones.errorText = "Authorization canceled";
        verify(findChild(card, "timeZoneError").visible && card.previewing);
        zones.applied("Asia/Kathmandu");
        verify(!card.previewing);
    }

    function test_pinRequiresConsentAndFreshFix() {
        const window = openWindow();
        const card = window.card;
        const zones = window.service;
        const pin = findChild(card, "timeZonePin");
        const toggle = findChild(card, "automaticTimeZone");
        const approval = findChild(card, "confirmDetectedZone");
        mouseClick(toggle);
        compare(zones.calls, [true]);
        verify(!toggle.checked && !pin.visible);
        zones.automatic = true;
        zones.automaticStatus = "locating";
        verify(toggle.checked && !pin.visible);
        zones.hasLocation = true;
        zones.automaticStatus = "ambiguous";
        verify(pin.visible && !approval.visible);
        zones.proposedZone = "Asia/Kathmandu";
        zones.automaticStatus = "confirmation-required";
        tryVerify(() => approval.visible && approval.enabled);
        waitForPolish(card.contentItem);
        mouseClick(approval);
        compare(zones.calls, [true, "confirm"]);
        zones.hasLocation = false;
        zones.automaticStatus = "stale";
        verify(!pin.visible && !approval.visible);
        const retry = findChild(card, "timeZoneRetry");
        waitForPolish(card.contentItem);
        mouseClick(retry);
        compare(zones.calls, [true, "confirm", "retry"]);
        zones.automaticStatus = "denied";
        verify(findChild(card, "timeZoneStatus").text.includes("denied"));
        zones.automaticStatus = "applying";
        verify(!toggle.enabled);
        zones.automaticStatus = "current";
        zones.hasLocation = true;
        verify(pin.visible);
        zones.automatic = false;
        verify(!pin.visible);
    }

    function test_compactMirroringDoesNotMoveGeography() {
        const window = openWindow(370);
        const card = window.card;
        const map = findChild(card, "timeZoneMap");
        const marker = findChild(card, "timeZoneMarker");
        const original = marker.x;
        card.LayoutMirroring.enabled = true;
        card.LayoutMirroring.childrenInherit = true;
        waitForRendering(card);
        compare(marker.x, original);
        verify(original < map.width / 2);
        for (const name of ["timeZoneMap", "timeZoneHeading", "timeZoneSearch", "automaticTimeZone"]) {
            const child = findChild(card, name);
            const x = child.mapToItem(card, 0, 0).x;
            verify(x >= 0 && x + child.width <= card.width + 0.5, name);
        }
    }
}
