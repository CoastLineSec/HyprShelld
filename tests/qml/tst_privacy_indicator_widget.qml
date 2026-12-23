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

    component Activity: QtObject {
        property bool available: true
        property bool active: false
        property list<string> applications: []
        property bool devicesAvailable: true
        property list<string> microphoneApplications: []
        property list<string> cameraApplications: []
        property bool usbCameraAvailable: true
        property int usbCameraCount: 0
    }

    Component {
        id: button
        PrivacyIndicatorButton { monitor: Activity {} }
    }
    Component {
        id: strip
        PrivacyIndicatorStrip {
            keyboardNavigationEnabled: true
            monitor: Activity {}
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
    function test_sharedActivityAcrossOutputs() {
        const top = createTemporaryObject(strip, testCase);
        const details = createTemporaryObject(panel, testCase, {trigger: null, y: 150});
        const connectPanel = face => {
            face.selectedTrigger = Qt.binding(() => details.trigger);
            face.panelRequested.connect(trigger => { details.trigger = trigger; });
        };
        const addSide = () => {
            const face = createTemporaryObject(strip, testCase, {
                x: 180, edge: "left", monitor: top.monitor,
                displaySettings: {showIdle: false, idleColor: "gray", captureColor: "#75deeb"}
            });
            connectPanel(face);
            return face;
        };
        connectPanel(top);
        const side = addSide();
        const topMic = findChild(top, "privacyMicrophoneButton");
        const sideMic = findChild(side, "privacyMicrophoneButton");
        compare(top.implicitWidth, 120);
        compare(side.implicitHeight, 0);
        top.monitor.microphoneApplications = ["Firefox", "Recorder"];
        compare(side.implicitHeight, 40);
        compare(Array.from(sideMic.applications), ["Firefox", "Recorder"]);
        compare(topMic.tone.toString(), "#ffc375");
        compare(sideMic.tone.toString(), "#75deeb");
        mouseClick(topMic);
        verify(topMic.selected && !sideMic.selected);
        mouseClick(sideMic);
        verify(sideMic.selected && !topMic.selected);

        side.destroy();
        tryCompare(details, "trigger", null);
        verify(topMic.capturing && !topMic.selected);
        top.monitor.microphoneApplications = ["Recorder"];
        mouseClick(topMic);
        const restored = addSide();
        const restoredMic = findChild(restored, "privacyMicrophoneButton");
        compare(Array.from(restoredMic.applications), ["Recorder"]);
        verify(topMic.selected && !restoredMic.selected);
        compare(restoredMic.tone.toString(), "#75deeb");
        top.monitor.microphoneApplications = [];
        compare(restored.implicitHeight, 0);
        verify(topMic.shown && !topMic.capturing);
    }

    function test_strip_data() {
        return test_visibility_data();
    }
    function test_strip(data) {
        const face = createTemporaryObject(strip, testCase, {edge: data.edge});
        const screen = findChild(face, "privacyIndicatorButton");
        const mic = findChild(face, "privacyMicrophoneButton");
        const camera = findChild(face, "privacyCameraButton");
        const vertical = data.edge === "left" || data.edge === "right";
        const position = item => vertical ? item.y : item.x;
        const length = () => vertical ? face.implicitHeight : face.implicitWidth;
        compare(length(), 120);
        compare(position(screen), 0);
        compare(position(mic), 40);
        compare(position(camera), 80);
        compare(mic.Accessible.name, "Microphone");
        compare(camera.Accessible.name, "Camera");
        for (const indicator of [screen, mic, camera]) {
            verify(indicator.shown && !indicator.capturing && !indicator.unavailable);
            compare(indicator.tone, ShellTheme.onSurfaceMuted);
            compare(indicator.Accessible.description, "No current activity");
            verify(!findChild(indicator, "privacyCaptureDot").visible);
        }
        face.displaySettings = {showIdle: false, idleColor: "gray", captureColor: "secondary"};
        compare(length(), 0);
        compare(face.implicitWidth, 0);
        compare(face.implicitHeight, 0);
        verify(!mic.visible && !camera.visible && mic.Accessible.ignored && camera.Accessible.ignored);
        face.monitor.cameraApplications = [""];
        compare(length(), 40);
        compare(position(camera), 0);
        compare(camera.tone, ShellTheme.secondary);
        verify(findChild(camera, "privacyCaptureDot").visible);
        face.monitor.microphoneApplications = ["Browser"];
        compare(length(), 80);
        compare(position(mic), 0);
        compare(position(camera), 40);
        verify(mic.enabled && !mic.Accessible.ignored && findChild(mic, "privacyCaptureDot").visible);
        compare(mic.tone, ShellTheme.secondary);
        face.monitor.active = true;
        face.monitor.microphoneApplications = [];
        compare(length(), 80);
        compare(position(camera), 40);
        face.monitor.active = false;
        compare(position(camera), 0);
        face.monitor.cameraApplications = [];
        compare(length(), 0);
    }

    function test_simultaneousActivity() {
        const face = createTemporaryObject(strip, testCase);
        const screen = findChild(face, "privacyIndicatorButton");
        const mic = findChild(face, "privacyMicrophoneButton");
        const camera = findChild(face, "privacyCameraButton");
        const details = createTemporaryObject(panel, testCase, {trigger: null});
        const heading = findChild(details, "barPanelHeading");
        const rows = findChild(details, "privacyApplications");
        const first = () => findChild(details, "privacyApplication-0");
        face.panelRequested.connect(trigger => {
            face.selectedTrigger = trigger;
            details.trigger = trigger;
        });
        face.monitor.applications = ["OBS Studio"];
        face.monitor.active = true;
        face.monitor.microphoneApplications = ["Firefox", "OBS Studio"];
        face.monitor.cameraApplications = [""];
        for (const indicator of [screen, mic, camera]) {
            verify(indicator.capturing && findChild(indicator, "privacyCaptureDot").visible);
            compare(indicator.tone.toString(), "#ffc375");
        }
        mouseClick(screen);
        tryVerify(() => first()?.name === "OBS Studio");
        compare(heading.text, "Screen capture");
        mouseClick(mic);
        compare(heading.text, "Microphone");
        verify(!screen.selected && mic.selected && !camera.selected);
        tryVerify(() => first()?.name === "Firefox" && rows.count === 2);
        compare(first().Accessible.description, "Using your microphone");
        tryVerify(() => findChild(details, "privacyApplication-1")?.name === "OBS Studio");
        face.monitor.microphoneApplications = ["Recorder"];
        tryVerify(() => first()?.name === "Recorder" && rows.count === 1);
        camera.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        compare(heading.text, "Camera");
        verify(!screen.selected && !mic.selected && camera.selected);
        tryVerify(() => first()?.name === "App unavailable");
        compare(first().Accessible.description, "Using your camera");
        face.monitor.cameraApplications = ["Video call"];
        tryVerify(() => first()?.name === "Video call");
        face.monitor.cameraApplications = [];
        tryCompare(rows, "count", 0);
        compare(findChild(details, "privacyStatus").text, "No current activity");
        verify(camera.selected && camera.shown && !camera.capturing && mic.capturing && screen.capturing);
        face.displaySettings = {showIdle: false, idleColor: "gray", captureColor: "amber"};
        verify(!camera.shown && !camera.enabled && mic.shown && screen.shown);
    }

    function test_partialAndOffline() {
        const face = createTemporaryObject(strip, testCase);
        const screen = findChild(face, "privacyIndicatorButton");
        const mic = findChild(face, "privacyMicrophoneButton");
        const camera = findChild(face, "privacyCameraButton");
        face.monitor.available = false;
        face.monitor.microphoneApplications = ["Recorder"];
        const details = createTemporaryObject(panel, testCase, {trigger: mic});
        const state = findChild(details, "privacyStatus");
        verify(screen.unavailable && mic.capturing && !camera.unavailable);
        compare(state.text, "In use now");
        details.trigger = screen;
        verify(state.text.includes("Screen capture status is unavailable"));
        face.monitor.devicesAvailable = false;
        verify(!mic.shown && !camera.shown && screen.shown);
        compare(face.implicitWidth, 40);
        verify(state.text.includes("microphone and camera") && state.text.includes("unavailable"));
        face.monitor.active = true;
        verify(screen.capturing && !screen.unavailable && state.text.includes("missing"));
        compare(details.applications.length, 1);
        face.monitor.active = false;
        face.monitor.devicesAvailable = true;
        face.monitor.available = true;
        verify(!screen.unavailable && mic.capturing && !camera.unavailable);
        compare(face.implicitWidth, 120);
    }

    function test_usbCameraPerWidget() {
        const top = createTemporaryObject(strip, testCase);
        const side = createTemporaryObject(strip, testCase, {
            x: 180, edge: "right", monitor: top.monitor,
            displaySettings: {checkUsbCameras: true, showIdle: false, idleColor: "gray", captureColor: "secondary"}
        });
        const topCamera = findChild(top, "privacyCameraButton");
        const camera = findChild(side, "privacyCameraButton");
        const details = createTemporaryObject(panel, testCase, {trigger: null});
        side.panelRequested.connect(trigger => { details.trigger = trigger; });
        const rows = findChild(details, "privacyApplications");
        const first = () => findChild(details, "privacyApplication-0");
        compare(side.implicitHeight, 0);
        top.monitor.usbCameraCount = 1;
        compare(side.implicitHeight, 40);
        verify(camera.capturing && findChild(camera, "privacyCaptureDot").visible);
        compare(camera.tone, ShellTheme.secondary);
        verify(!topCamera.capturing && topCamera.usbCameraCount === 0);
        compare(topCamera.status, "No current activity");
        mouseClick(camera);
        compare(details.trigger, camera);
        compare(details.applications.length, 0);
        tryVerify(() => first()?.name === "USB camera activity");
        compare(first().Accessible.description, "App unavailable");
        top.monitor.usbCameraCount = 2;
        compare(rows.count, 1);
        compare(first().Accessible.description, "2 cameras · App unavailable");
        details.trigger = topCamera;
        tryCompare(rows, "count", 0);
        details.trigger = camera;
        tryCompare(rows, "count", 1);
        side.displaySettings = {checkUsbCameras: false, showIdle: false, idleColor: "gray", captureColor: "secondary"};
        tryCompare(rows, "count", 0);
        compare(side.implicitHeight, 0);
        verify(!camera.capturing && camera.Accessible.ignored);
        compare(top.monitor.usbCameraCount, 2);
    }

    function test_usbCameraAndPipeWire() {
        const face = createTemporaryObject(strip, testCase, {
            displaySettings: Object.assign({}, PrivacyIndicatorWidgetSettings.defaults, {checkUsbCameras: true})
        });
        const camera = findChild(face, "privacyCameraButton");
        const screen = findChild(face, "privacyIndicatorButton");
        const details = createTemporaryObject(panel, testCase, {
            trigger: camera, desktopEntries: [{id: "org.example.Meeting", name: "USB camera activity"}]
        });
        const state = findChild(details, "privacyStatus");
        const rows = findChild(details, "privacyApplications");
        const row = index => findChild(details, "privacyApplication-" + index);
        face.monitor.cameraApplications = ["org.example.Meeting", ""];
        face.monitor.usbCameraCount = 1;
        tryVerify(() => rows.count === 3 && row(2)?.name === "USB camera activity");
        compare(row(0).Accessible.description, "org.example.Meeting");
        compare(row(1).name, "App unavailable");
        compare(row(1).Accessible.description, "Using your camera");
        compare(row(2).entry, null);
        compare(row(2).Accessible.description, "App unavailable");
        // The monitor matched the hardware to a PipeWire recipient.
        face.monitor.usbCameraCount = 0;
        tryCompare(rows, "count", 2);
        verify(camera.capturing);
        face.monitor.usbCameraAvailable = false;
        verify(state.text.includes("USB camera detection is unavailable") && state.text.includes("In use"));
        compare(rows.count, 2);
        face.monitor.cameraApplications = [];
        verify(!camera.capturing && state.text.includes("USB camera detection is unavailable"));

        face.monitor.usbCameraAvailable = true;
        face.monitor.usbCameraCount = 1;
        face.monitor.available = false;
        face.monitor.devicesAvailable = false;
        verify(screen.unavailable && camera.capturing && !camera.unavailable);
        compare(camera.tone.toString(), "#ffc375");
        verify(state.text.includes("In use") && state.text.includes("PipeWire is unavailable"));
        tryVerify(() => rows.count === 1 && row(0)?.name === "USB camera activity");
        details.trigger = screen;
        verify(state.text.includes("may be missing") && !state.text.includes("camera status is unavailable"));
        details.trigger = camera;
        face.monitor.usbCameraCount = 0;
        tryCompare(rows, "count", 0);
        verify(!camera.capturing && state.text.includes("compatible USB cameras only"));
        face.monitor.usbCameraAvailable = false;
        verify(camera.unavailable && !camera.shown);
        compare(face.implicitWidth, 40);
        face.monitor.usbCameraAvailable = true;
        face.monitor.usbCameraCount = 1;
        tryCompare(rows, "count", 1);
        face.monitor = null;
        tryCompare(rows, "count", 0);
        verify(!camera.capturing && !camera.shown);
    }

    function test_unrelatedActivityKeepsPosition() {
        const face = createTemporaryObject(strip, testCase);
        const mic = findChild(face, "privacyMicrophoneButton");
        const camera = findChild(face, "privacyCameraButton");
        const apps = Array.from({length: 10}, (_, i) => "Recorder " + i);
        face.monitor = {available: true, devicesAvailable: true, microphoneApplications: apps};
        const details = createTemporaryObject(panel, testCase, {trigger: mic});
        const rows = findChild(details, "privacyApplications");
        tryCompare(rows, "count", 10);
        rows.forceActiveFocus(Qt.TabFocusReason);
        rows.currentIndex = 9;
        tryVerify(() => rows.contentY > 0);
        // A shared monitor notification invalidates all three application bindings.
        face.monitor = {available: true, devicesAvailable: true, microphoneApplications: apps.slice(),
            cameraApplications: ["Camera app"]};
        verify(camera.capturing);
        compare(rows.currentIndex, 9);
        verify(rows.activeFocus && rows.contentY > 0);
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

    function test_applicationIdentity() {
        const face = createTemporaryObject(button, testCase, {resource: "microphone"});
        const entries = [
            {id: "org.example.Meeting", name: "Demo Call", icon: "meeting-icon"},
            {id: "org.example.Recorder", name: "Demo Call", icon: "recorder-icon"},
            {id: "chromium", name: "Chromium", icon: "chromium-icon"}
        ];
        const icons = [];
        const details = createTemporaryObject(panel, testCase, {
            trigger: face,
            desktopEntries: entries,
            iconResolver: icon => { icons.push(icon); return ""; }
        });
        const row = index => findChild(details, "privacyApplication-" + index);
        const detail = index => findChild(details, "privacyAppDetail-" + index);
        face.monitor.microphoneApplications = ["org.example.Meeting", "org.example.Recorder"];
        tryVerify(() => row(0)?.name === "Demo Call" && row(1)?.name === "Demo Call");
        compare(detail(0).text, "org.example.Meeting");
        compare(detail(1).text, "org.example.Recorder");
        compare(row(1).Accessible.description, "org.example.Recorder");
        verify(icons.includes("meeting-icon") && icons.includes("recorder-icon"));

        face.monitor.microphoneApplications = ["Chromium", "Demo Call"];
        tryVerify(() => row(0)?.name === "Chromium" && row(1)?.name === "Demo Call");
        compare(detail(0).text, "Using your microphone");
        verify(icons.includes("chromium-icon"));
        compare(row(1).entry, null);
        face.monitor.microphoneApplications = ["org.example.Unknown"];
        tryVerify(() => row(0)?.name === "org.example.Unknown");
        compare(row(0).entry, null);
        verify(icons.every(icon => entries.some(entry => entry.icon === icon)));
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
