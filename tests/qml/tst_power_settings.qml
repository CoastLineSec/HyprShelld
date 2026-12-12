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
            writable: true
            busy: false
            errorText: ""
        }
    }
    SignalSpy { id: write; signalName: "saveRequested" }
    SignalSpy { id: enable; signalName: "enableRequested" }
    SignalSpy { id: add; signalName: "addRequested" }
    function init() {
        write.clear();
        enable.clear();
        add.clear();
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
