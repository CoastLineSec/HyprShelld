pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: suite

    name: "ControlCenter"
    visible: true
    when: windowShown
    width: 406
    height: 568

    Component {
        id: fixture

        ControlCenter {
            id: center

            foreground: true
            property string requestedRoute: ""
            property bool alertsOpened: false
            property string requestedSection: ""
            onSettingsRequested: (route, section) => {
                requestedRoute = route;
                requestedSection = section;
            }
            onNotificationsRequested: alertsOpened = true
            preferences: QtObject {
                property string preferredBluetoothAdapter: ""
                property bool nightLightRoutineSupported: true
                property bool hyprsunsetAvailable: true
                property bool nightLightEnabled: false
                property string nightLightOverride: ""
                property bool available: true
                property bool busy: false
                property string appearanceMode: "light"
                property bool connectedFrameSupported: true
                property bool connectedFrameEnabled: false
                function setAppearanceMode(mode) { appearanceMode = mode; }
                function setConnectedFrameEnabled(on) { connectedFrameEnabled = on; }
            }
            network: ({kind: "wifi", connectionName: "Studio"})
            bluetooth: ({available: true, adapters: [{address: "test", powered: true, powerKnown: true, blocked: false}],
                readoutAdapter: "test", connectedDevices: [{name: "Headphones", address: "headset"}]})
            audio: QtObject {
                property bool available: true
                property int volume: 48
                property int maximumVolume: 100
                property bool muted: false
                property bool devicePending: false
                property string selectedDevice: "speaker"
                property int changes: 0
                function setVolume(level) { volume = level; ++changes; }
                function toggleMute() { muted = !muted; }
            }
            backlight: QtObject {
                property bool available: true
                property int percent: 76
                property int stepPercent: 1
                property bool busy: false
                property string errorText: ""
                property int deviceRevision: 1
                property int changes: 0
                function setPercent(level) { percent = level; ++changes; }
            }
            notifications: ListModel {
                property bool available: true
                readonly property int activeCount: count
                ListElement {
                    entryAppName: "Emaild"
                    entrySummary: "Meeting"
                    entryBody: "Today's agenda"
                }
            }
            windowLayout: "dwindle"
        }
    }

    function openPanel() {
        ShellTheme.previewMode = "light";
        const panel = createTemporaryObject(fixture, suite);
        waitForRendering(panel);
        return panel;
    }

    function cleanup() { ShellTheme.previewMode = ""; }

    function test_routesAndLiveStatus() {
        const panel = openPanel();
        const bluetooth = findChild(panel, "controlBluetooth");
        compare(bluetooth.status, "Headphones");
        mouseClick(bluetooth);
        compare(panel.requestedRoute, "settings.bluetooth");
        mouseClick(findChild(panel, "controlNetwork"));
        compare(panel.requestedRoute, "settings.network");
        mouseClick(findChild(panel, "controlLayout"));
        compare(panel.requestedRoute, "settings.windows");
        compare(panel.requestedSection, "");
        mouseClick(findChild(panel, "controlNightLight"));
        compare(panel.requestedRoute, "settings.appearance.night-light");
        compare(panel.requestedSection, "night-light");
        mouseClick(findChild(panel, "controlDisplaySettings"));
        compare(panel.requestedRoute, "settings.displays.brightness");
        compare(panel.requestedSection, "brightness");
        compare(panel.activeAlerts, 1);
        mouseClick(findChild(panel, "controlNotifications"));
        verify(panel.alertsOpened);
        panel.foreground = false;
        compare(panel.activeAlerts, 0);
        verify(!findChild(panel, "controlNotifications").enabled);
        verify(!findChild(panel, "controlVolume").enabled);
    }

    function test_switchesRespectAutomaticAppearance() {
        const panel = openPanel();
        mouseClick(findChild(panel, "controlFrame"));
        verify(panel.preferences.connectedFrameEnabled);
        const dark = findChild(panel, "controlDark");
        mouseClick(dark);
        compare(panel.preferences.appearanceMode, "dark");
        panel.preferences.appearanceMode = "automatic";
        verify(!dark.visible);
        panel.preferences.busy = true;
        verify(!findChild(panel, "controlFrame").enabled);
    }

    function test_levelsRetainDevice() {
        const panel = openPanel();
        const volume = findChild(panel, "controlVolume");
        compare(volume.value, 48);
        compare(panel.audio.changes, 0);
        mouseClick(volume, volume.width * 0.75, volume.height / 2);
        verify(panel.audio.volume > 70);
        compare(panel.audio.changes, 1);
        const brightness = findChild(panel, "controlBrightness");
        compare(panel.backlight.changes, 0);
        mouseClick(brightness, brightness.width * 0.5, brightness.height / 2);
        verify(panel.backlight.percent < 51);
        compare(panel.backlight.changes, 1);
        mousePress(brightness, brightness.width * 0.5, brightness.height / 2);
        ++panel.backlight.deviceRevision;
        mouseMove(brightness, brightness.width * 0.3, brightness.height / 2);
        mouseRelease(brightness, brightness.width * 0.3, brightness.height / 2);
        compare(panel.backlight.changes, 1);
        panel.backlight.available = false;
        verify(!brightness.enabled);
    }
}
