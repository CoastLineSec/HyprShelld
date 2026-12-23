pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "PrivacyIndicatorWidget"
    when: windowShown
    visible: true
    width: 420
    height: 480

    QtObject {
        id: preferences
        property bool available: false
        property string controlStyle: "simple"
        property string appearanceMode: "dark"
        property string appearanceAutomationSource: "desktop"
        property string scheduledAppearanceMode: ""
    }
    Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding { target: ControlMetrics; property: "contrastPreference"; value: 0 }

    Component {
        id: button
        PrivacyIndicatorButton {
            monitor: QtObject {
                property bool available: true
                property bool active: false
                property list<string> applications: []
            }
        }
    }
    Component {
        id: panel
        PrivacyIndicatorPanel {
            y: 48
            width: 326
            height: Math.min(implicitHeight, 420)
        }
    }

    function init() {
        preferences.controlStyle = "simple";
        preferences.appearanceMode = "dark";
    }

    function test_visibility_data() {
        return ["top", "bottom", "left", "right"].map(edge => ({tag: edge, edge}));
    }
    function test_visibility(data) {
        const face = createTemporaryObject(button, testCase, {edge: data.edge});
        const dot = findChild(face, "privacyCaptureDot");
        verify(face.shown && !face.capturing && !face.unavailable && !dot.visible);
        compare(face.tone, ShellTheme.onSurfaceMuted);
        compare(face.status, "No current activity");
        face.displaySettings = {showIdle: false, idleColor: "gray", captureColor: "amber"};
        verify(!face.shown && !face.visible && face.Accessible.ignored);
        compare(face.implicitWidth, 0);
        compare(face.implicitHeight, 0);
        face.monitor.active = true;
        verify(face.shown && face.capturing && dot.visible);
        compare(face.implicitWidth, 40);
        compare(face.implicitHeight, 40);
        compare(face.tone.toString(), "#ffc375");
        face.monitor.available = false;
        verify(face.capturing && dot.visible && !face.unavailable);
        face.monitor.active = false;
        verify(face.shown && !dot.visible && face.unavailable);
        compare(face.status, "Status unavailable");
        face.monitor.available = true;
        verify(!face.shown && !face.visible);
    }

    function test_profile_data() {
        return ["simple", "fluid", "structured", "precise"].map(style => ({tag: style, style}));
    }
    function test_profile(data) {
        preferences.controlStyle = data.style;
        const face = createTemporaryObject(button, testCase, {
            displaySettings: {showIdle: true, idleColor: "secondary", captureColor: "primary"}
        });
        const details = createTemporaryObject(panel, testCase, {trigger: face});
        compare(face.tone, ShellTheme.secondary);
        face.monitor.active = true;
        face.monitor.applications = ["OBS Studio"];
        compare(face.tone, ShellTheme.primary);
        preferences.appearanceMode = "light";
        compare(face.tone, ShellTheme.primary);
        compare(details.tone, ShellTheme.primary);
        tryVerify(() => !!findChild(details, "privacyApplication-0"));
        compare(findChild(details, "privacyApplication-0").radius, ControlMetrics.menuRadius);
        const heading = findChild(details, "barPanelHeading");
        tryVerify(() => heading.visible && !heading.truncated);
        face.displaySettings = {showIdle: true, idleColor: "#ee8899", captureColor: "#ee8899"};
        compare(details.tone.toString(), "#ee8899");
        const dot = findChild(face, "privacyCaptureDot");
        verify(dot.visible);
        face.monitor.active = false;
        compare(face.tone.toString(), "#ee8899");
        verify(!dot.visible);
    }

    function test_liveDetails() {
        const face = createTemporaryObject(button, testCase);
        const details = createTemporaryObject(panel, testCase, {trigger: face});
        const state = findChild(details, "privacyStatus");
        const rows = findChild(details, "privacyApplications");
        const first = () => findChild(details, "privacyAppName-0");
        compare(state.text, "No current activity");
        compare(rows.count, 0);
        face.monitor.active = true;
        tryVerify(() => first()?.text === "App unavailable");
        compare(state.text, "In use now");
        face.monitor.available = false;
        verify(state.text.includes("In use now") && state.text.includes("missing"));
        face.monitor.available = true;
        face.monitor.applications = ["OBS Studio", ""];
        tryCompare(rows, "count", 2);
        tryVerify(() => first()?.text === "OBS Studio"
            && findChild(details, "privacyAppName-1")?.text === "App unavailable");
        const label = "<b>" + "Long".repeat(90) + "</b>";
        face.monitor.applications = [label];
        tryVerify(() => first()?.text === label && first().truncated);
        compare(first().textFormat, Text.PlainText);
        face.monitor.active = false;
        tryCompare(rows, "count", 0);
        compare(state.text, "No current activity");
        face.monitor.available = false;
        verify(state.text.includes("unavailable"));
        compare(rows.count, 0);
        details.trigger = null;
        verify(state.text.includes("unavailable"));
        compare(rows.count, 0);
    }

    function test_keyboardAndScrolling() {
        const face = createTemporaryObject(button, testCase);
        let opened = 0;
        face.clicked.connect(() => ++opened);
        face.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        mouseClick(face);
        compare(opened, 2);
        face.monitor.active = true;
        face.monitor.applications = Array.from({length: 10}, (_, i) => "App " + i);
        const details = createTemporaryObject(panel, testCase, {trigger: face});
        let dismissed = 0;
        details.dismissRequested.connect(() => ++dismissed);
        const rows = findChild(details, "privacyApplications");
        const close = findChild(details, "privacyDismiss");
        tryVerify(() => rows.ScrollBar.vertical.visible && rows.count === 10);
        close.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Down);
        tryVerify(() => rows.activeFocus);
        for (let i = 0; i < 9; ++i)
            keyClick(Qt.Key_Down);
        tryCompare(rows, "currentIndex", 9);
        tryVerify(() => rows.contentY > 0);
        keyClick(Qt.Key_Escape);
        compare(dismissed, 1);
        face.monitor.active = false;
        tryVerify(() => close.activeFocus);
        mouseClick(close);
        compare(dismissed, 2);
    }
}
