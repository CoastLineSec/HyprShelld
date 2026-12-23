//@ pragma ShellId hyprshelld-component-hosts-test
//@ pragma StateDir $BASE/hyprshelld/component-hosts-test
//@ pragma CacheDir $BASE/hyprshelld/component-hosts-test
//@ pragma DataDir $BASE/hyprshelld/component-hosts-test

pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import HyprShelld.UI
import "bard/components" as SurfaceComponents

ShellRoot {
    id: root

    property int stage: 0
    property bool failed: false
    property var firstBefore: null
    property var secondBefore: null
    readonly property string firstInstanceId:
        "7b4e2329-4320-4e15-894d-218fa690d782"
    readonly property string secondInstanceId:
        "d520f90e-1521-4e0d-9ddc-ae20a4e948da"
    readonly property string launcherInstanceId:
        "e4e9c694-3f36-4a4d-9f66-62cb6d7649d5"
    property int launcherRequestCount: 0
    property string launcherRequestOutput: ""
    property int timeRequestCount: 0
    property Item weatherTrigger
    property Item calendarTrigger
    property Item microphoneTrigger
    property Item bluetoothTrigger
    property Item mediaTrigger
    property Item privacyTrigger
    property Item powerTrigger
    property Item monitorTrigger
    property Item networkTrigger
    property Item audioTrigger
    property int calendarKind: BarWidgetPopout.NoPanel
    readonly property var validSettings: ({
        showIdentifiers: true,
        showNames: false,
        showApplications: false,
        maximumApplications: 3,
        occupiedOnly: false,
        scrollMode: "disabled"
    })
    property var instances: [
        root.fallbackActivation(root.firstInstanceId),
        root.fallbackActivation(root.secondInstanceId)
    ]

    function fallbackActivation(instanceId) {
        return {
            instanceId: instanceId,
            componentId:
                "io.github.coastlinesec.hyprshelld.workspace-switcher",
            componentType: "bar-widget",
            packageDigest: "",
            runtimeKind: "builtin-v1",
            factory: "workspace-switcher",
            settings: Object.assign({}, root.validSettings),
            compiledFallback: true
        };
    }

    function launcherActivation() {
        return {
            instanceId: root.launcherInstanceId,
            componentId: "io.github.coastlinesec.hyprshelld.launcher",
            componentType: "bar-widget",
            packageDigest: "",
            runtimeKind: "builtin-v1",
            factory: "launcher",
            settings: {},
            compiledFallback: true
        };
    }

    function findNamed(item, name) {
        if (!item)
            return null;
        if (item.objectName === name)
            return item;

        const children = item.children || [];
        for (let index = 0; index < children.length; ++index) {
            const result = root.findNamed(children[index], name);
            if (result)
                return result;
        }
        return null;
    }

    function timeActivation() {
        return {
            instanceId: "f7a734d1-310f-414f-9d6b-dc316f607534",
            componentId: "io.github.coastlinesec.hyprshelld.time",
            componentType: "bar-widget",
            packageDigest: "",
            runtimeKind: "builtin-v1",
            factory: "time",
            settings: {},
            compiledFallback: true
        };
    }

    function check(condition, message) {
        if (condition)
            return true;

        root.failed = true;
        console.error("COMPONENT_HOSTS_FAIL: " + message);
        Qt.quit();
        return false;
    }

    function schedule(milliseconds) {
        runner.interval = milliseconds;
        runner.restart();
    }

    function advance() {
        if (root.failed)
            return;

        if (root.stage === 0) {
            const timedFactory = root.findNamed(
                host,
                "builtinComponentFactory-" + root.firstInstanceId
            );
            if (!root.check(timedFactory
                    && timedFactory.stabilizationWindowMs === 2000,
                    "declarative stabilization window drifted")) {
                return;
            }
            const hostileLabel = root.findNamed(
                hostileDeclarative,
                "declarativeTextPillLabel"
            );
            if (!root.check(hostileLabel
                    && hostileLabel.text === "<img src='file:///tmp/x'>"
                    && hostileLabel.textFormat === Text.PlainText
                    && hostileDeclarative.color === ShellTheme.floating
                    && hostileDeclarative.border.color
                        === ShellTheme.primary
                    && hostileLabel.color === ShellTheme.onSurface,
                    "declarative text was not pinned to plain text")) {
                return;
            }
            const validLoader = root.findNamed(
                validFactory,
                "builtinComponentLoader"
            );
            const unknownLoader = root.findNamed(
                unknownFactory,
                "builtinComponentLoader"
            );
            const invalidSettingsLoader = root.findNamed(
                invalidSettingsFactory,
                "builtinComponentLoader"
            );
            const legacySettingsLoader = root.findNamed(
                legacySettingsFactory,
                "builtinComponentLoader"
            );
            const validSwitcher = root.findNamed(
                validFactory,
                "workspaceSwitcher"
            );
            const launcherLoader = root.findNamed(
                launcherHost,
                "builtinComponentLoader"
            );
            const launcherButton = root.findNamed(
                launcherHost,
                "launcherButtonControl"
            );
            const invalidLauncherLoader = root.findNamed(
                invalidLauncherFactory,
                "builtinComponentLoader"
            );
            if (!root.check(validLoader && validLoader.active
                    && root.findNamed(
                        validFactory,
                        "workspaceSwitcherComponent"
                    ) && validSwitcher
                    && validSwitcher["showIdentifiers"]
                    && !validSwitcher["showNames"],
                    "compiled fallback did not load identifier settings")) {
                return;
            }
            if (!root.check(launcherLoader && launcherLoader.active
                    && launcherButton && launcherButton.enabled
                    && invalidLauncherLoader
                    && !invalidLauncherLoader.active,
                    "protected Launcher factory did not load")) {
                return;
            }
            // On a thick side bar, all upright buttons span the bar width
            // and keep their original target length along the bar.
            const windowWidget = root.findNamed(launcherHost, "activeWindowWidget");
            if (!root.check(windowWidget && !windowWidget.active && windowWidget.implicitWidth === 0
                    && windowWidget.implicitHeight === 0 && !windowWidget.summary,
                    "active window did not collapse without focus data"))
                return;
            const media = root.findNamed(launcherHost, "mediaButton");
            if (!root.check(media && !media.shown && media.implicitHeight === 0,
                    "an idle player did not release its bar slot"))
                return;
            const privacy = root.findNamed(launcherHost, "privacyIndicatorButton");
            if (!root.check(privacy && !privacy.shown && privacy.implicitHeight === 0,
                    "an idle privacy indicator did not release its bar slot"))
                return;
            const tray = root.findNamed(launcherHost, "systemTrayWidget");
            if (!root.check(tray && tray.vertical && tray.implicitHeight === 0 && launcherHost.implicitWidth === 376,
                    "empty tray did not collapse between launcher and audio; region width " + launcherHost.implicitWidth))
                return;
            const weather = root.findNamed(weatherHost, "weatherButton");
            if (!root.check(weather && weather.width === 64 && weather.stackedReadout
                    && weather.readout === "—" && weather.placeId === "c-0123456789abcdef0123",
                    "Weather did not receive its pinned side-bar settings"))
                return;
            weather.enabled = true;
            weather.click();
            if (!root.check(root.weatherTrigger === weather, "Weather lost its panel anchor"))
                return;
            weatherHost.instances = [];
            const audio = root.findNamed(launcherHost, "audioButton");
            if (!root.check(audio && audio.width === 64 && audio.height === 40,
                    "side-bar audio did not retain its upright hit area"))
                return;
            // The headless fixture has no seat. Exercise the host route independently.
            audio.enabled = true;
            audio.click();
            if (!root.check(root.audioTrigger === audio, "audio click lost its panel anchor"))
                return;
            const mic = root.findNamed(launcherHost, "microphoneButton");
            if (!root.check(mic && mic.width === 64 && mic.height === 40,
                    "microphone lost its upright side-bar target"))
                return;
            // The reflow check below exercises the missing device readout.
            mic.audio = ({available: false, devices: []});
            mic.enabled = true;
            mic.click();
            if (!root.check(root.microphoneTrigger === mic && root.audioTrigger === audio,
                    "microphone click did not use its own anchor"))
                return;
            const monitor = root.findNamed(launcherHost, "systemMonitorButton");
            if (!root.check(monitor && monitor.width === 64 && monitor.height === 40
                    && monitor.summary.includes("35%") && monitor.summary.includes("61%"),
                    "system readings did not reach the upright widget"))
                return;
            monitor.enabled = true;
            monitor.click();
            if (!root.check(root.monitorTrigger === monitor, "system monitor click lost its panel anchor"))
                return;
            const network = root.findNamed(launcherHost, "networkButton");
            if (!root.check(network && network.width === 64 && network.height === 40
                    && network.summary.includes("Fixture connection"), "network status did not reach the upright widget"))
                return;
            network.enabled = true;
            network.click();
            if (!root.check(root.networkTrigger === network, "network click lost its panel anchor"))
                return;
            const bluetooth = root.findNamed(launcherHost, "bluetoothButton");
            if (!root.check(bluetooth && bluetooth.width === 64 && bluetooth.height === 40 && !bluetooth.readout
                    && bluetooth.summary.includes("Fixture adapter"), "Bluetooth adapter did not reach the upright widget"))
                return;
            bluetooth.enabled = true;
            bluetooth.click();
            if (!root.check(root.bluetoothTrigger === bluetooth, "Bluetooth click lost its panel anchor"))
                return;
            const power = root.findNamed(launcherHost, "powerButton");
            if (!root.check(power && power.width === 64 && power.height === 40, "power button lost its upright target"))
                return;
            power.enabled = true;
            power.click();
            if (!root.check(root.powerTrigger === power, "power click lost its panel anchor"))
                return;
            const bell = root.findNamed(launcherHost, "notificationButton");
            if (!root.check(bell && bell.width === 64 && bell.height === 40
                    && launcherButton.width === 64 && launcherButton.height === 40,
                    "side-bar buttons lost their upright hit areas"))
                return;
            launcherButton.click();
            const timeButton = root.findNamed(timeHost, "timeWidgetControl");
            const invalidTimeLoader = root.findNamed(invalidTimeFactory, "builtinComponentLoader");
            const extraTimeLoader = root.findNamed(extraTimeFactory, "builtinComponentLoader");
            if (!root.check(timeButton && timeButton.enabled
                    && invalidTimeLoader && !invalidTimeLoader.active
                    && extraTimeLoader && !extraTimeLoader.active,
                    "Time factory accepted invalid settings or did not render")) {
                return;
            }
            timeButton.click();
            if (!root.check(root.timeRequestCount === 1,
                    "Time click did not request Time settings through the host")) {
                return;
            }
            const calendarFactory = root.findNamed(timeHost, "builtinComponentFactory-" + root.secondInstanceId);
            const calendarClock = root.findNamed(calendarFactory, "timeComponent");
            const calendarButton = root.findNamed(calendarFactory, "timeWidgetControl");
            if (!root.check(calendarButton && calendarButton.enabled, "calendar clock missing"))
                return;
            calendarButton.click();
            if (!root.check(root.calendarTrigger === calendarClock
                    && root.calendarKind === BarWidgetPopout.Calendar && root.timeRequestCount === 1,
                    "calendar click did not preserve the invoking instance through the host"))
                return;
            if (!root.check(root.launcherRequestCount === 1
                    && root.launcherRequestOutput === "DP-4",
                    "Launcher request did not retain its bar output")) {
                return;
            }
            if (!root.check(unknownLoader && !unknownLoader.active
                    && invalidSettingsLoader
                    && !invalidSettingsLoader.active
                    && legacySettingsLoader
                    && !legacySettingsLoader.active,
                    "closed factory accepted an unknown or invalid tuple")) {
                return;
            }

            root.firstBefore = root.findNamed(
                host,
                "builtinComponentFactory-" + root.firstInstanceId
            );
            root.secondBefore = root.findNamed(
                host,
                "builtinComponentFactory-" + root.secondInstanceId
            );
            if (!root.check(root.firstBefore && root.secondBefore
                    && root.firstBefore.x < root.secondBefore.x
                    && host.implicitWidth > 0,
                    "initial keyed host order was not materialized")) {
                return;
            }

            launcherHost.media = {activeTrack: true, stopped: false, player: {identity: "Radio",
                isPlaying: true, trackTitle: "The shipping forecast", trackArtist: "", trackArtUrl: ""}};
            launcherHost.captureMonitor = {available: true, active: true, applications: ["OBS Studio"],
                devicesAvailable: true, microphoneApplications: ["Firefox", "OBS Studio"], cameraApplications: ["Firefox"],
                usbCameraAvailable: true, usbCameraCount: 0};
            // A crowded side rail must shorten the graphs without clipping fixed controls.
            launcherHost.width = Qt.binding(() => launcherHost.implicitWidth - 110);
            launcherHost.instances = launcherHost.instances.map(entry => {
                if (entry.factory === "system-monitor")
                    return Object.assign({}, entry, {settings: Object.assign({}, SystemMonitorWidgetSettings.defaults,
                        {metrics: "all", display: "graph-percent", graphWidth: "64"})});
                if (entry.factory === "bluetooth")
                    return Object.assign({}, entry, {settings: Object.assign({}, BluetoothWidgetSettings.defaults,
                        {display: "count", layout: "stacked"})});
                if (entry.factory === "microphone")
                    return Object.assign({}, entry, {settings: Object.assign({}, AudioWidgetSettings.defaults, {
                        showLevel: true, unit: "decibels", layout: "stacked", order: "value-first", emphasis: "value"
                    })});
                return entry;
            });
            root.instances = [
                root.fallbackActivation(root.secondInstanceId),
                root.fallbackActivation(root.firstInstanceId)
            ];
            ++root.stage;
            root.schedule(100);
            return;
        }

        if (root.stage === 1) {
            if (!root.check(!root.findNamed(weatherHost, "weatherButton"),
                    "Removing Weather left a button in the host"))
                return;
            const monitor = root.findNamed(launcherHost, "systemMonitorButton");
            if (!root.check(monitor && monitor.graphMode && monitor.width === 64
                    && Math.abs(monitor.implicitHeight - monitor.height - 110) < 0.01,
                    "mini graphs did not yield space to the neighboring buttons"))
                return;
            const media = root.findNamed(launcherHost, "mediaButton");
            if (!root.check(media && media.shown && media.width === 64 && media.height === 40
                    && !media.showText && media.summary.includes("The shipping forecast"),
                    "the upright player did not reappear after playback started"))
                return;
            media.enabled = true;
            media.click();
            if (!root.check(root.mediaTrigger === media, "media click lost its panel anchor"))
                return;
            const privacy = root.findNamed(launcherHost, "privacyIndicatorButton");
            if (!root.check(privacy && privacy.capturing && privacy.width === 64 && privacy.height === 40
                    && privacy.monitor.applications[0] === "OBS Studio",
                    "screen capture did not restore the upright privacy indicator"))
                return;
            privacy.enabled = true;
            privacy.click();
            if (!root.check(root.privacyTrigger === privacy, "privacy click lost its panel anchor"))
                return;
            const micPrivacy = root.findNamed(launcherHost, "privacyMicrophoneButton");
            const cameraPrivacy = root.findNamed(launcherHost, "privacyCameraButton");
            if (!root.check(micPrivacy && cameraPrivacy && micPrivacy.capturing && cameraPrivacy.capturing
                    && micPrivacy.width === 64 && cameraPrivacy.width === 64
                    && micPrivacy.y === 40 && cameraPrivacy.y === 80 && cameraPrivacy.height === 40,
                    "simultaneous activity did not stack on the side bar"))
                return;
            for (const indicator of [micPrivacy, cameraPrivacy]) {
                indicator.enabled = true;
                indicator.click();
                if (!root.check(root.privacyTrigger === indicator, "device click lost its own privacy panel anchor"))
                    return;
            }
            launcherHost.captureMonitor = {available: true, active: false, applications: [],
                devicesAvailable: true, microphoneApplications: [], cameraApplications: [],
                usbCameraAvailable: true, usbCameraCount: 1};
            if (!root.check(cameraPrivacy.capturing && cameraPrivacy.usbCameraCount === 1
                    && cameraPrivacy.applications.length === 0 && !micPrivacy.shown && !privacy.shown,
                    "USB camera activity lost its indicator or appeared as an application"))
                return;
            launcherHost.captureMonitor = Object.assign({}, launcherHost.captureMonitor, {usbCameraCount: 0});
            const bluetooth = root.findNamed(launcherHost, "bluetoothButton");
            if (!root.check(bluetooth && bluetooth.stackedReadout && bluetooth.width === 64
                    && bluetooth.height === bluetooth.implicitHeight && bluetooth.readout === "2",
                    "Bluetooth count did not reflow on the side bar"))
                return;
            const speaker = root.findNamed(launcherHost, "audioButton");
            const microphone = root.findNamed(launcherHost, "microphoneButton");
            if (!root.check(speaker && !speaker.showsLevel && microphone && microphone.showsLevel
                    && microphone.displaySettings.unit === "decibels" && microphone.width === 64
                    && microphone.height > 40 && root.findNamed(microphone, "audioFaceValue").text === "—",
                    "changed microphone face did not reflow independently on the side bar"))
                return;
            const first = root.findNamed(
                host,
                "builtinComponentFactory-" + root.firstInstanceId
            );
            const second = root.findNamed(
                host,
                "builtinComponentFactory-" + root.secondInstanceId
            );
            if (!root.check(first === root.firstBefore
                    && second === root.secondBefore
                    && second.x < first.x,
                    "keyed reorder recreated delegates or kept stale order")) {
                return;
            }

            // This models the first authoritative plan being empty. The host
            // must not recreate the compiled first-run fallback.
            root.instances = [];
            ++root.stage;
            root.schedule(100);
            return;
        }

        if (!root.check(root.privacyTrigger && !root.privacyTrigger.shown && root.privacyTrigger.height === 0,
                "ending capture did not collapse the privacy indicator"))
            return;

        if (!root.check(host.implicitWidth === 0
                && !root.findNamed(
                    host,
                    "builtinComponentFactory-" + root.firstInstanceId
                )
                && !root.findNamed(
                    host,
                    "builtinComponentFactory-" + root.secondInstanceId
                ), "authoritative empty plan resurrected fallback content")) {
            return;
        }

        console.info("COMPONENT_HOSTS_PASS");
        Qt.quit();
    }

    QtObject {
        id: workspaceSource

        property bool available: false
        property bool actionsAvailable: false
        property var snapshot: ({
            revision: 0,
            monitors: [],
            workspaces: [],
            clients: []
        })

        function activateWorkspace(outputName, workspaceId) {
            return false;
        }

        function activateWindow(outputName, workspaceId, address) {
            return false;
        }
    }

    SurfaceComponents.BuiltinComponentFactory {
        id: validFactory

        width: implicitWidth
        height: 40
        outputName: "DP-4"
        workspaceSource: workspaceSource
        interactive: false
        animationsEnabled: false
        activation: root.fallbackActivation(root.firstInstanceId)
    }

    SurfaceComponents.BuiltinComponentFactory {
        id: unknownFactory

        width: implicitWidth
        height: 40
        outputName: "DP-4"
        workspaceSource: workspaceSource
        interactive: false
        animationsEnabled: false
        activation: Object.assign(
            {},
            root.fallbackActivation(root.firstInstanceId),
            { factory: "untrusted-qml-path" }
        )
    }

    SurfaceComponents.BuiltinComponentFactory {
        id: invalidSettingsFactory

        width: implicitWidth
        height: 40
        outputName: "DP-4"
        workspaceSource: workspaceSource
        interactive: false
        animationsEnabled: false
        activation: Object.assign(
            {},
            root.fallbackActivation(root.firstInstanceId),
            {
                settings: Object.assign({}, root.validSettings, {
                    showIdentifiers: "true"
                })
            }
        )
    }

    SurfaceComponents.BuiltinComponentFactory {
        id: legacySettingsFactory

        width: implicitWidth
        height: 40
        outputName: "DP-4"
        workspaceSource: workspaceSource
        interactive: false
        animationsEnabled: false
        activation: Object.assign(
            {},
            root.fallbackActivation(root.firstInstanceId),
            {
                settings: {
                    labelMode: "numbers",
                    showApplications: false,
                    maximumApplications: 3,
                    occupiedOnly: false,
                    scrollMode: "disabled"
                }
            }
        )
    }

    SurfaceComponents.BuiltinComponentFactory {
        id: invalidLauncherFactory

        width: implicitWidth
        height: 40
        outputName: "DP-4"
        workspaceSource: workspaceSource
        interactive: true
        animationsEnabled: false
        activation: Object.assign(
            {},
            root.launcherActivation(),
            { settings: { unexpected: true } }
        )
    }

    SurfaceComponents.BarComponentHost {
        id: host

        width: implicitWidth
        height: 40
        outputName: "DP-4"
        workspaceSource: workspaceSource
        interactive: false
        animationsEnabled: false
        instances: root.instances
    }

    SurfaceComponents.BarComponentHost {
        id: weatherHost
        width: implicitWidth
        height: 64
        verticalBar: true
        outputName: "DP-4"
        workspaceSource: workspaceSource
        animationsEnabled: false
        instances: [{
            instanceId: "test-weather",
            componentId: "io.github.coastlinesec.hyprshelld.weather",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "weather",
            compiledFallback: false,
            settings: Object.assign({}, WeatherWidgetSettings.defaults,
                {placeId: "c-0123456789abcdef0123", layout: "stacked"})
        }]
        onPanelRequested: (trigger, kind) => {
            if (kind === BarWidgetPopout.Weather)
                root.weatherTrigger = trigger;
        }
    }

    SurfaceComponents.BarComponentHost {
        id: launcherHost

        width: implicitWidth
        height: 64
        verticalBar: true
        outputName: "DP-4"
        workspaceSource: workspaceSource
        interactive: true
        animationsEnabled: false
        bluetooth: ({available: true, readoutAdapter: "00:00:00:00:00:01",
            connectedDevices: [{name: "Fixture keyboard"}, {name: "Fixture mouse"}],
            adapters: [{address: "00:00:00:00:00:01", name: "Fixture adapter", powered: true, powerKnown: true}]})
        systemMonitor: ({available: true, cpuPercent: 35, memoryPercent: 61, usedKiB: 610, totalKiB: 1000})
        captureMonitor: ({available: true, active: false, applications: [],
            devicesAvailable: true, microphoneApplications: [], cameraApplications: [],
            usbCameraAvailable: true, usbCameraCount: 0})
        network: ({kind: "ethernet", connectionName: "Fixture connection", interfaceName: "eth0", strength: -1})
        instances: [root.launcherActivation(), {
            instanceId: "test-tray",
            componentId: "io.github.coastlinesec.hyprshelld.system-tray",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "system-tray",
            compiledFallback: false,
            settings: {}
        }, {
            instanceId: "test-audio",
            componentId: "io.github.coastlinesec.hyprshelld.audio",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "audio",
            compiledFallback: false,
            settings: {}
        }, {
            instanceId: "test-microphone",
            componentId: "io.github.coastlinesec.hyprshelld.microphone",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "microphone",
            compiledFallback: false,
            settings: {}
        }, {
            instanceId: "test-system-monitor",
            componentId: "io.github.coastlinesec.hyprshelld.system-monitor",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "system-monitor",
            compiledFallback: false,
            settings: Object.assign({}, SystemMonitorWidgetSettings.defaults, {metrics: "cpu", display: "icon"})
        }, {
            instanceId: "test-network",
            componentId: "io.github.coastlinesec.hyprshelld.network",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "network",
            compiledFallback: false,
            settings: {}
        }, {
            instanceId: "test-bluetooth",
            componentId: "io.github.coastlinesec.hyprshelld.bluetooth",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "bluetooth",
            compiledFallback: false,
            settings: {}
        }, {
            instanceId: "test-active-window",
            componentId: "io.github.coastlinesec.hyprshelld.active-window",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "active-window",
            compiledFallback: false,
            settings: ActiveWindowWidgetSettings.defaults
        }, {
            instanceId: "test-media",
            componentId: "io.github.coastlinesec.hyprshelld.media",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "media",
            compiledFallback: false,
            settings: MediaWidgetSettings.defaults
        }, {
            instanceId: "test-privacy",
            componentId: "io.github.coastlinesec.hyprshelld.privacy-indicator",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "privacy-indicator",
            compiledFallback: false,
            settings: Object.assign({}, PrivacyIndicatorWidgetSettings.defaults, {showIdle: false, checkUsbCameras: true})
        }, {
            instanceId: "test-power",
            componentId: "io.github.coastlinesec.hyprshelld.power",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "power",
            compiledFallback: false,
            settings: PowerWidgetSettings.defaults
        }, {
            instanceId: "test-bell",
            componentId: "io.github.coastlinesec.hyprshelld.notifications",
            componentType: "bar-widget",
            packageDigest: "a".repeat(64),
            runtimeKind: "builtin-v1",
            factory: "notifications",
            compiledFallback: false,
            settings: {}
        }]

        onPanelRequested: (trigger, kind) => {
            if (kind === BarWidgetPopout.Audio)
                root.audioTrigger = trigger;
            else if (kind === BarWidgetPopout.Microphone)
                root.microphoneTrigger = trigger;
            else if (kind === BarWidgetPopout.Bluetooth)
                root.bluetoothTrigger = trigger;
            else if (kind === BarWidgetPopout.Media)
                root.mediaTrigger = trigger;
            else if (kind === BarWidgetPopout.PrivacyIndicator)
                root.privacyTrigger = trigger;
            else if (kind === BarWidgetPopout.Power)
                root.powerTrigger = trigger;
            else if (kind === BarWidgetPopout.SystemMonitor)
                root.monitorTrigger = trigger;
            else if (kind === BarWidgetPopout.Network)
                root.networkTrigger = trigger;
        }
        onLauncherRequested: outputName => {
            ++root.launcherRequestCount;
            root.launcherRequestOutput = outputName;
        }
    }

    SurfaceComponents.DeclarativeComponentFactory {
        id: hostileDeclarative

        width: implicitWidth
        height: 40
        displayText: "<img src='file:///tmp/x'>"
        tooltipText: "<b>plain tooltip</b>"
        maximumWidth: 240
    }

    SurfaceComponents.BarComponentHost {
        id: timeHost
        width: implicitWidth
        height: 40
        outputName: "DP-4"
        workspaceSource: workspaceSource
        animationsEnabled: false
        instances: [
            root.timeActivation(),
            Object.assign({}, root.timeActivation(), {instanceId: root.secondInstanceId,
                settings: {displayMode: "time", dateStyle: "short", customDateFormat: "yyyy-MM-dd", clickAction: "calendar"}})
        ]
        onPanelRequested: (trigger, kind) => {
            root.calendarTrigger = trigger;
            root.calendarKind = kind;
        }
        onTimeSettingsRequested: ++root.timeRequestCount
    }

    SurfaceComponents.BuiltinComponentFactory {
        id: extraTimeFactory
        width: implicitWidth
        height: 40
        outputName: "DP-4"
        workspaceSource: workspaceSource
        animationsEnabled: false
        activation: Object.assign({}, root.timeActivation(), {
            settings: { showSeconds: false, leadingZero: false, showPeriod: true }
        })
    }

    SurfaceComponents.BuiltinComponentFactory {
        id: invalidTimeFactory
        width: implicitWidth
        height: 40
        outputName: "DP-4"
        workspaceSource: workspaceSource
        animationsEnabled: false
        activation: Object.assign({}, root.timeActivation(), {
            settings: { showSeconds: "true" }
        })
    }

    Timer {
        id: runner

        interval: 100
        repeat: false
        running: true
        onTriggered: root.advance()
    }
}
