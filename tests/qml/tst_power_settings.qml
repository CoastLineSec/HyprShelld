import QtQuick
import QtTest
import "../../src/settings" as Settings
import "../../src/settings/BarWidgetOrder.js" as WidgetOrder

TestCase {
    id: testCase
    name: "PowerSettings"
    width: 640
    height: 700
    visible: true
    when: windowShown

    readonly property string pkg: "io.github.coastlinesec.hyprshelld.power"
    function catalog() {
        return [{id: pkg, name: "Power", origin: "system", packageDigest: "a", runtime: {factory: "power"},
            settingsDefinitions: [
                {scope: "instance", type: "boolean", key: "showHibernate", label: "Hibernate", defaultValue: true},
                {scope: "instance", type: "boolean", key: "showLogout", label: "Log out", defaultValue: true},
                {scope: "instance", type: "boolean", key: "confirmActions", label: "Confirm power actions", defaultValue: true}
            ]}];
    }
    function snapshot() {
        return {revision: 11, components: {[pkg]: {packageDigest: "a", enabled: true}},
            layouts: {bars: {main: {regions: {start: [], center: ["first"], end: ["second"]}}}},
            instances: {
                first: {componentId: pkg, enabled: true, settings: {showLogout: false}},
                second: {componentId: pkg, enabled: true, settings: {}}
            }};
    }
    Component {
        id: page
        Settings.PowerSettingsPage {
            width: testCase.width
            height: testCase.height
            catalog: testCase.catalog()
            snapshot: testCase.snapshot()
            order: WidgetOrder.describe(snapshot, catalog)
            hibernateSupported: false
            powerProfiles: PowerProfilesFixture {}
            chargeLimits: QtObject {
                property var batteries: []
                property var batteryHealth: []
                property var requests: []
                function setEnabled(path: string, enabled: bool) {
                    requests = requests.concat([{path, enabled}]);
                }
            }
            warningPreferences: QtObject {
                property bool available: true
                property bool busy: false
                property bool batteryWarningsSupported: true
                property bool batteryWarningsEnabled: true
                property string lastErrorOperation: ""
                property string lastErrorMessage: ""
                property var requests: []
                function setBatteryWarningsEnabled(value: bool) { requests = requests.concat(value); }
            }
            writable: true
            busy: false
            errorText: ""
        }
    }
    Component {
        id: displaysPage
        Settings.DisplaysPage {
            width: testCase.width
            height: testCase.height
            backlight: BacklightFixture {}
        }
    }
    SignalSpy { id: brightnessLink; signalName: "brightnessRequested" }
    SignalSpy { id: write; signalName: "saveRequested" }
    SignalSpy { id: enable; signalName: "enableRequested" }
    SignalSpy { id: add; signalName: "addRequested" }
    function init() {
        write.clear();
        enable.clear();
        add.clear();
    }
    function test_powerLinksToDisplaysWithoutChangingTheWidget() {
        const view = createTemporaryObject(page, this, {order: null, writable: false});
        write.target = view;
        brightnessLink.target = view;
        const link = findChild(view, "powerDisplayBrightness");
        verify(link.enabled);
        link.click();
        compare(brightnessLink.count, 1);
        compare(write.count, 0);
    }

    function test_brightnessIndependentOfWidgetAndConfigService() {
        const view = createTemporaryObject(displaysPage, this);
        const slider = findChild(view, "displayBrightnessSlider");
        const unavailable = findChild(view, "brightnessUnavailable");
        verify(unavailable.visible);
        view.revealBrightness();
        compare(view.backlight.requests.length, 0);
        const provider = view.backlight;
        verify(!slider.visible);
        provider.percent = 0;
        provider.available = true;
        verify(slider.visible && slider.enabled);
        verify(!unavailable.visible);
        compare(slider.Accessible.description, "0%");
        // Accessibility value edits take the same route as pointer and keyboard.
        slider.value = 25;
        compare(Array.from(provider.requests), [25]);
        compare(slider.value, 0);
        provider.percent = 25;
        compare(slider.Accessible.description, "25%");
        compare(slider.value, 25);
        provider.available = false;
        verify(!slider.visible);
        compare(write.count, 0);
    }

    function test_healthWithoutChargeLimitsAndPartialReadings() {
        const view = createTemporaryObject(page, this, {order: null, writable: false, locale: Qt.locale("de_DE")});
        const provider = view.chargeLimits;
        const first = {path: "/b/BAT0", label: "Internal", fullWh: 46.25, designWh: 60, cycles: 0};
        const second = {path: "/b/BAT1", label: "Keyboard base", designWh: 24};
        const field = (name, pack) => findChild(view, "batteryHealth" + name + "-" + pack.path);
        const heading = findChild(view, "batteryHealthHeading");
        verify(!heading.visible);
        provider.batteryHealth = [first, second];
        verify(heading.visible);
        verify(!findChild(view, "chargeLimitSwitch-" + first.path));
        compare(field("Label", first).text, "Internal");
        compare(field("Label", second).text, "Keyboard base");
        const full = field("Full", first);
        const design = field("Design", first);
        compare(full.Accessible.name, "Full-charge capacity: 46,3 Wh");
        compare(design.Accessible.name, "Design capacity: 60,0 Wh");
        compare(field("Cycles", first).Accessible.name, "Charge cycles: 0");
        verify(field("Cycles", first).visible);
        compare(field("Full", second).value, "Unavailable");
        compare(field("Design", second).value, "24,0 Wh");
        verify(!field("Cycles", second).visible);
        tryVerify(() => design.x > full.x && design.y === full.y);
        view.width = 300;
        tryVerify(() => design.x === full.x && design.y > full.y);

        provider.batteryHealth = [Object.assign({}, first, {fullWh: 0.02}), {path: second.path, label: second.label}];
        compare(full.value, "<0,1 Wh");
        verify(field("Unavailable", second).visible && !field("Design", second).visible);
        provider.batteryHealth = [];
        verify(!heading.visible && !field("Label", first) && !field("Label", second));
    }

    function test_chargeLimitNamesTheOnlyEligiblePackInAMultiBatterySystem() {
        const view = createTemporaryObject(page, this);
        const provider = view.chargeLimits;
        const internal = {path: "/b/BAT0", label: "Internal"};
        const base = {path: "/b/BAT1", label: "Keyboard base"};
        provider.batteryHealth = [internal, base];
        provider.batteries = [Object.assign({}, base, {enabled: false, writable: true, busy: false})];
        const toggle = findChild(view, "chargeLimitSwitch-" + base.path);
        compare(toggle.Accessible.name, "Charge limit for Keyboard base");
        provider.batteryHealth = [base];
        compare(toggle.Accessible.name, "Battery charge limit");
        provider.batteryHealth = [];
        compare(toggle.Accessible.name, "Battery charge limit");
    }

    function test_healthRefreshPreservesChargeLimitFocus() {
        const view = createTemporaryObject(page, this);
        const provider = view.chargeLimits;
        const pack = {path: "/b/BAT0", label: "Internal"};
        provider.batteries = [Object.assign({}, pack, {enabled: false, writable: true, busy: false})];
        provider.batteryHealth = [pack];
        const toggle = findChild(view, "chargeLimitSwitch-" + pack.path);
        toggle.forceActiveFocus(Qt.TabFocusReason);
        keyPress(Qt.Key_Space);
        provider.batteryHealth = [Object.assign({}, pack, {cycles: 32})];
        verify(toggle.activeFocus && toggle.pressed);
        keyRelease(Qt.Key_Space);
        compare(Array.from(provider.requests), [{path: pack.path, enabled: true}]);
    }

    function test_replacingBatteryCancelsItsPendingKeyPress() {
        const view = createTemporaryObject(page, this);
        const limits = view.chargeLimits;
        const first = {path: "/b/BAT0", label: "Internal", enabled: false, busy: false, writable: true,
                       startThreshold: -1, endThreshold: 80, errorText: ""};
        limits.batteries = [first];
        const toggle = findChild(view, "chargeLimitSwitch-" + first.path);
        toggle.forceActiveFocus(Qt.TabFocusReason);
        keyPress(Qt.Key_Space);
        verify(toggle.pressed);
        limits.batteries = [Object.assign({}, first, {path: "/b/BAT1"})];
        keyRelease(Qt.Key_Space);
        compare(limits.requests.length, 0);
    }

    function test_chargeLimitsFollowEachSupportedBattery() {
        const view = createTemporaryObject(page, this, {order: null, writable: false, busy: true});
        const limits = view.chargeLimits;
        const first = {path: "/b/BAT0", label: "Internal battery", enabled: false, busy: false, writable: true,
                       startThreshold: 70, endThreshold: 80, errorText: ""};
        const second = {path: "/b/BAT1", label: "Secondary battery", enabled: true, busy: false, writable: true,
                        startThreshold: -1, endThreshold: 85, errorText: ""};
        const control = battery => findChild(view, "chargeLimitSwitch-" + battery.path);
        verify(!control(first));
        limits.batteries = [first, second];
        const toggle = control(first);
        verify(toggle.enabled && !toggle.checked);
        compare(toggle.Accessible.name, "Charge limit for Internal battery");
        verify(control(second).checked);
        compare(control(second).Accessible.description, "Charging stops at 85%.");

        toggle.forceActiveFocus(Qt.TabFocusReason);
        tryCompare(toggle, "activeFocus", true);
        keyClick(Qt.Key_Space);
        compare(Array.from(limits.requests), [{path: first.path, enabled: true}]);
        verify(!toggle.checked);
        limits.batteries = [Object.assign({}, first, {busy: true}), second];
        verify(!toggle.enabled && !toggle.checked && control(second).enabled);
        compare(toggle.Accessible.description, "Changing the charge limit…");
        limits.batteries = [Object.assign({}, first, {errorText: "Permission denied"}), second];
        verify(control(first) === toggle && toggle.enabled && !toggle.checked);
        verify(toggle.activeFocus);
        compare(findChild(view, "chargeLimitError-" + first.path).text, "Permission denied");
        limits.batteries = [Object.assign({}, first, {enabled: true}), second];
        verify(toggle.checked);
        compare(toggle.Accessible.description, "Charging starts below 70% and stops at 80%.");
        limits.batteries = [Object.assign({}, first, {enabled: true, writable: false}), second];
        verify(!toggle.enabled && toggle.checked && control(second).enabled);
        compare(toggle.Accessible.description, "Showing the last confirmed setting.");

        limits.batteries = [Object.assign({}, second, {endThreshold: -1, startThreshold: 55})];
        verify(!control(first));
        compare(control(second).Accessible.name, "Battery charge limit");
        compare(control(second).Accessible.description, "Charging starts below 55%.");
        limits.batteries = [Object.assign({}, second, {endThreshold: -1})];
        compare(control(second).Accessible.description, "The battery manages its charging limit.");
        limits.batteries = [];
        verify(!control(second));
        compare(limits.requests.length, 1);
    }

    function test_batteryWarningsUseGlobalPreferencesWithoutAWidget() {
        const view = createTemporaryObject(page, this, { order: null, writable: false, busy: true });
        const preferences = view.warningPreferences;
        const toggle = findChild(view, "batteryWarningsSwitch");
        verify(toggle.enabled && toggle.checked);
        toggle.click();
        compare(Array.from(preferences.requests), [false]);
        verify(toggle.checked);
        preferences.batteryWarningsEnabled = false;
        verify(!toggle.checked);
        preferences.busy = true;
        verify(!toggle.enabled);
        preferences.busy = false;
        preferences.batteryWarningsSupported = false;
        verify(!toggle.enabled);
    }

    function test_systemProfilesWorkWithoutAWidgetAndReflectProviderDecisions() {
        const view = createTemporaryObject(page, this, {order: null, writable: false, busy: true});
        write.target = view;
        enable.target = view;
        add.target = view;
        const provider = view.powerProfiles;
        const status = findChild(view, "powerProfileStatus");
        verify(status.visible && status.text.includes("unavailable"));
        provider.profiles = ["power-saver", "balanced", "performance"];
        provider.activeProfile = "balanced";
        provider.available = true;
        const performance = findChild(view, "powerProfile_performance");
        const balanced = findChild(view, "powerProfile_balanced");
        verify(performance.enabled && balanced.checked);
        provider.performanceInhibited = "lap-detected";
        tryVerify(() => !performance.enabled && balanced.enabled && status.text.includes("lap"));
        provider.performanceInhibited = "";
        provider.performanceDegraded = "high-operating-temperature";
        verify(performance.enabled && status.text.includes("limited") && status.text.includes("hot"));
        provider.performanceDegraded = "vendor-specific";
        compare(status.text, "Performance is temporarily limited.");
        performance.click();
        compare(Array.from(provider.requests), ["performance"]);
        verify(balanced.checked && !performance.checked);
        provider.errorText = "Access denied.";
        const error = findChild(view, "powerProfileError");
        tryVerify(() => error.visible && error.text === "Access denied.");
        provider.activeProfile = "performance";
        provider.errorText = "";
        tryVerify(() => performance.checked && !balanced.checked && !error.visible);
        performance.click();
        compare(provider.requests.length, 1);
        provider.profiles = ["balanced"];
        provider.activeProfile = "balanced";
        tryVerify(() => !findChild(view, "powerProfile_performance"));
        verify(findChild(view, "powerProfile_balanced").checked);
        compare(write.count + enable.count + add.count, 0);
    }
    function test_saveTargetsSelectedInstanceAndWaitsForAcknowledgement() {
        const view = createTemporaryObject(page, this, {instanceId: "second"});
        verify(view);
        write.target = view;
        const confirmation = findChild(view, "powerSetting-confirmActions");
        verify(confirmation.checked);
        confirmation.click();
        compare(write.count, 1);
        const saved = write.signalArguments[0][0];
        compare(saved.instances.second.settings.confirmActions, false);
        compare(saved.instances.first.settings, {showLogout: false});
        compare(saved.revision, 11);
        verify(confirmation.checked);
        view.snapshot = saved;
        tryCompare(confirmation, "checked", false);
        view.instanceId = "first";
        tryCompare(confirmation, "checked", true);
        tryCompare(findChild(view, "powerSetting-showLogout"), "checked", false);
    }
    function test_hibernatePreferenceFollowsCapabilityAndPlacement() {
        const view = createTemporaryObject(page, this, {instanceId: "second"});
        write.target = view;
        const key = "powerSetting-showHibernate";
        verify(!findChild(view, key));
        view.hibernateSupported = true;
        tryVerify(() => !!findChild(view, key));
        verify(findChild(view, key).checked);
        findChild(view, key).click();
        compare(write.count, 1);
        const saved = write.signalArguments[0][0];
        compare(saved.instances.second.settings.showHibernate, false);
        compare(saved.instances.first.settings, {showLogout: false});
        view.snapshot = saved;
        view.hibernateSupported = false;
        tryVerify(() => !findChild(view, key));
        compare(write.count, 1);
        view.hibernateSupported = true;
        tryVerify(() => !!findChild(view, key) && !findChild(view, key).checked);
    }
    function test_disabledWidgetCanBeConfiguredBeforeEnabling() {
        const source = snapshot();
        source.components[pkg].enabled = false;
        const view = createTemporaryObject(page, this, {snapshot: source});
        verify(view);
        enable.target = view;
        verify(findChild(view, "powerSetting-confirmActions").enabled);
        const show = findChild(view, "enablePowerWidget");
        verify(!show.checked);
        show.click();
        compare(Array.from(enable.signalArguments[0]), ["a", true]);
        verify(!show.checked);
        source.components[pkg].enabled = true;
        view.snapshot = JSON.parse(JSON.stringify(source));
        tryCompare(show, "checked", true);
    }
    function test_removedRequestedInstanceRequiresChoosingAnother() {
        const view = createTemporaryObject(page, this, {instanceId: "removed"});
        verify(view);
        compare(view.row, null);
        const choose = findChild(view, "powerWidgetPlacement");
        verify(choose.visible);
        compare(choose.currentIndex, -1);
        view.instanceId = "second";
        compare(view.row.id, "second");
    }
    function test_missingPlacementAndStaleCatalog() {
        const source = snapshot();
        source.instances = {};
        source.layouts.bars.main.regions = {start: [], center: [], end: []};
        const view = createTemporaryObject(page, this, {snapshot: source});
        verify(view);
        add.target = view;
        const button = findChild(view, "addPowerWidget");
        verify(button.visible && button.enabled);
        button.click();
        compare(Array.from(add.signalArguments[0]), ["a"]);
        source.components[pkg].packageDigest = "other";
        view.snapshot = JSON.parse(JSON.stringify(source));
        tryCompare(button, "enabled", false);
        view.snapshot = snapshot();
        view.writable = false;
        verify(!findChild(view, "powerSetting-showLogout").enabled);
    }
}
