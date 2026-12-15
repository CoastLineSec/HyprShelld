import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings
import HyprShelld.UI
import "../../src/settings/BarWidgetOrder.js" as WidgetOrder

TestCase {
    name: "ClockPlacement"
    readonly property string clock: "io.github.coastlinesec.hyprshelld.time"
    readonly property string timeId: "f7a734d1-310f-414f-9d6b-dc316f607534"
    readonly property string dateId: "fc226093-d3dd-44e1-a480-4ace393013fc"
    readonly property var defaults: ({
        displayMode: "date-time", layout: "inline", order: "time-first", emphasis: "equal", stackAlignment: "center",
        dateStyle: "short", customDateFormat: "yyyy-MM-dd", clickAction: "calendar",
        showLocalEvents: true, sharedCalendars: []
    })

    function catalog() {
        return [
            {id: clock, name: "Date & Time", origin: "system", packageDigest: "clock",
             runtime: {factory: "time"}, settingsDefinitions: Object.keys(defaults).map(key =>
                 ({key, scope: "instance", defaultValue: defaults[key]}))},
            {id: "other", name: "Other", origin: "system", packageDigest: "other"}
        ];
    }

    function fixture(settings, enabled = true) {
        return {
            revision: "7",
            components: {[clock]: {enabled: true, packageDigest: "clock"}, other: {enabled: true, packageDigest: "other"}},
            instances: {
                [timeId]: {componentId: clock, enabled, settings},
                other: {componentId: "other", enabled: true, settings: {text: "Nearby"}},
                remote: {componentId: clock, enabled: true, settings: {displayMode: "date"}}
            },
            layouts: {bars: {
                main: {outputs: {mode: "names", names: ["DP-1"]}, regions: {start: [], center: ["other", timeId], end: []}},
                remote: {outputs: {mode: "names", names: ["DP-2"]}, regions: {start: ["remote"], center: [], end: []}}
            }}
        };
    }

    function describe(snapshot) { return WidgetOrder.describe(snapshot, catalog()); }

    readonly property string monitor: "io.github.coastlinesec.hyprshelld.system-monitor"

    function monitors() {
        const snapshot = fixture({});
        snapshot.components[monitor] = {enabled: true, packageDigest: "monitor"};
        snapshot.instances.first = {componentId: monitor, enabled: true,
            settings: {sectionOrder: "gpu,cpu,memory,storage,sensors,virtualMachines,applications",
                showCpu: false, expandedSections: "gpu,applications"}};
        snapshot.layouts.bars.main.regions.center.unshift("first");
        return snapshot;
    }

    function monitorOrder(snapshot) {
        const entries = catalog();
        entries.push({id: monitor, name: "System Monitor", origin: "system", packageDigest: "monitor",
                      runtime: {factory: "system-monitor"}, settingsDefinitions: [{key: "showCpu"}]});
        return WidgetOrder.describe(snapshot, entries);
    }

    function test_monitorPlacements() {
        const snapshot = monitors();
        const order = monitorOrder(snapshot);
        compare(WidgetOrder.removeWidget(snapshot, order, "first"), null);
        compare(WidgetOrder.duplicateWidget(snapshot, order, "first", timeId), null);
        compare(WidgetOrder.duplicateWidget(snapshot, order, "first", "invalid"), null);
        compare(WidgetOrder.duplicateWidget(snapshot, order, timeId, dateId), null);
        const copy = WidgetOrder.duplicateWidget(snapshot, order, "first", dateId);
        compare(copy.layouts.bars.main.regions.center, ["first", dateId, "other", timeId]);
        compare(copy.instances[dateId], snapshot.instances.first);
        copy.instances[dateId].settings.expandedSections = "";
        compare(copy.instances.first.settings.expandedSections, "gpu,applications");
        compare(WidgetOrder.removeWidget(copy, monitorOrder(copy), dateId), snapshot);
        const placed = monitorOrder(copy);
        copy.revision = "8";
        compare(WidgetOrder.removeWidget(copy, placed, "first"), null);
        copy.components.other.packageDigest = "changed";
        compare(WidgetOrder.removeWidget(copy, monitorOrder(copy), "first"), null);
        compare(WidgetOrder.duplicateWidget(copy, monitorOrder(copy), "first", TimeWidgetSettings.newInstanceId()), null);
        snapshot.components[monitor].enabled = false;
        compare(WidgetOrder.duplicateWidget(snapshot, monitorOrder(snapshot), "first", dateId), null);
        snapshot.components[monitor].enabled = true;
        for (let i = Object.keys(snapshot.instances).length; i < 512; ++i)
            snapshot.instances["extra" + i] = snapshot.instances.other;
        compare(WidgetOrder.duplicateWidget(snapshot, monitorOrder(snapshot), "first", dateId), null);
    }

    function test_keyboardAndMonitorCountsAreIndependent() {
        const snapshot = monitors();
        const keyboard = "io.github.coastlinesec.hyprshelld.keyboard-layout";
        snapshot.components[keyboard] = {enabled: true, packageDigest: "kb"};
        snapshot.instances.board = {componentId: keyboard, enabled: true, settings: {keyboard: "usb-1"}};
        snapshot.layouts.bars.main.regions.end.push("board");
        const catalogEntries = catalog().concat([
            {id: monitor, name: "System Monitor", origin: "system", packageDigest: "monitor",
                runtime: {factory: "system-monitor"}},
            {id: keyboard, name: "Keyboard Layout", origin: "system", packageDigest: "kb",
                runtime: {factory: "keyboard-layout"}}
        ]);
        const order = WidgetOrder.describe(snapshot, catalogEntries);
        compare(WidgetOrder.removeWidget(snapshot, order, "first"), null);
        compare(WidgetOrder.removeWidget(snapshot, order, "board"), null);
        const copy = WidgetOrder.duplicateWidget(snapshot, order, "board", dateId);
        compare(copy.layouts.bars.main.regions.end, ["board", dateId]);
        const duplicated = WidgetOrder.describe(copy, catalogEntries);
        compare(WidgetOrder.removeWidget(copy, duplicated, "first"), null);
        compare(WidgetOrder.removeWidget(copy, duplicated, dateId), snapshot);
        copy.instances[dateId].enabled = false;
        compare(WidgetOrder.removeWidget(copy, WidgetOrder.describe(copy, catalogEntries), "board"), null);
    }

    Component {
        id: orderWindow
        Window {
            visible: true
            width: 360
            height: 760
            property alias card: card
            Settings.BarWidgetOrderCard {
                id: card
                width: parent.width
                writable: true
                order: null
            }
        }
    }

    Component {
        id: widgetEditor
        Settings.BarWidgetSettingsDialog {
            definitions: [{key: "mode"}]
            savedSettings: ({mode: "compact"})
            current: savedSettings
            writable: true
            busy: false
            errorText: ""
            saveButtonName: "saveTestWidget"
        }
    }

    function footerButton(dialog, id, label) {
        const button = findChild(dialog.footer, id);
        verify(button && button.visible);
        compare(button.Accessible.role, Accessible.Button);
        compare(button.Accessible.name, label);
        verify(!button.Accessible.ignored);
        return button;
    }

    function test_widgetEditorFooter() {
        const window = createTemporaryObject(orderWindow, null);
        window.requestActivate();
        tryCompare(window, "active", true);
        const dialog = createTemporaryObject(widgetEditor, window.contentItem);
        let requests = [];
        dialog.settingsRequested.connect(settings => requests.push(settings));
        dialog.edit("example");
        tryCompare(dialog, "opened", true);
        const cancel = footerButton(dialog, "barCancelWidgetSettings", "Cancel");
        const save = footerButton(dialog, "saveTestWidget", "Save");
        verify(cancel.x < save.x);
        verify(!save.enabled);
        dialog.draft = {mode: "wide"};
        verify(save.enabled);
        cancel.forceActiveFocus(Qt.TabFocusReason);
        tryCompare(cancel, "activeFocus", true);
        keyClick(Qt.Key_Return);
        tryCompare(dialog, "visible", false);
        compare(requests.length, 0);

        dialog.edit("example");
        tryCompare(dialog, "opened", true);
        verify(!save.enabled);
        dialog.draft = {mode: "wide"};
        cancel.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Tab);
        tryCompare(save, "activeFocus", true);
        keyClick(Qt.Key_Enter);
        compare(requests, [{mode: "wide"}]);
        verify(dialog.opened);
        dialog.busy = true;
        verify(!save.enabled);
        compare(save.Accessible.name, "Saving…");
        dialog.savedSettings = requests[0];
        tryCompare(dialog, "visible", false);
    }

    function test_monitorRemovalConfirmation() {
        const window = createTemporaryObject(orderWindow, null);
        window.requestActivate();
        tryCompare(window, "active", true);
        const card = window.card;
        const snapshot = monitors();
        card.order = monitorOrder(snapshot);
        let duplicate = "";
        let removed = "";
        card.duplicateWidgetRequested.connect(id => { duplicate = id; });
        card.removeWidgetRequested.connect(id => { removed = id; });
        const button = () => findChild(card, "barRemoveMonitor-first");
        verify(!button().visible);
        findChild(card, "barDuplicateMonitor-first").click();
        compare(duplicate, "first");
        const copy = WidgetOrder.duplicateWidget(snapshot, card.order, duplicate, dateId);
        card.order = monitorOrder(copy);
        tryVerify(() => button()?.visible);
        button().click();
        const dialog = findChild(card, "barMonitorRemoval");
        tryCompare(dialog, "opened", true);
        const confirm = footerButton(dialog, "barConfirmMonitorRemoval", "Remove");
        const cancel = footerButton(dialog, "barCancelMonitorRemoval", "Cancel");
        verify(confirm.x < cancel.x);
        tryCompare(cancel, "activeFocus", true);
        verify(dialog.contentItem.text.includes("Center, position 1"));
        card.writable = false;
        verify(!confirm.enabled);
        card.writable = true;
        keyClick(Qt.Key_Return);
        tryCompare(dialog, "visible", false);
        compare(removed, "");
        button().click();
        tryCompare(dialog, "opened", true);
        copy.revision = "8";
        card.order = monitorOrder(copy);
        tryCompare(dialog, "visible", false);
        compare(removed, "");
        button().click();
        tryCompare(dialog, "opened", true);
        tryCompare(cancel, "activeFocus", true);
        keyClick(Qt.Key_Tab);
        tryCompare(confirm, "activeFocus", true);
        keyClick(Qt.Key_Space);
        compare(removed, "first");
    }

    function test_splitAndRecombine_data() {
        const rows = [];
        for (const order of ["time-first", "date-first"]) {
            for (const visible of [true, false])
                rows.push({tag: order + (visible ? "-shown" : "-hidden"), order, visible});
        }
        return rows;
    }

    function test_splitAndRecombine(data) {
        const saved = Object.assign({}, defaults, {layout: "stacked", order: data.order, emphasis: "time", stackAlignment: "right",
            dateStyle: "custom", customDateFormat: "dddd, d MMMM", clickAction: "time-settings",
            sharedCalendars: ["bccb07d3-c379-42e1-b082-cb7770aa968e"]});
        const original = fixture(saved, data.visible);
        const split = WidgetOrder.splitClock(original, describe(original), timeId, dateId);
        compare(original.layouts.bars.main.regions.center, ["other", timeId]);
        compare(original.instances[timeId].settings, saved);
        compare(split.layouts.bars.main.regions.center, data.order === "time-first"
            ? ["other", timeId, dateId] : ["other", dateId, timeId]);
        compare(split.instances[dateId].settings, Object.assign({}, saved, {displayMode: "date"}));
        compare(split.instances[timeId].settings, Object.assign({}, saved, {displayMode: "time"}));
        compare(split.instances[dateId].enabled, data.visible);
        const order = describe(split);
        const peers = WidgetOrder.clockPeers(order, timeId);
        compare(peers.map(row => row.id), [dateId]);
        compare(peers[0].name, "Date");
        compare(peers[0].instanceEnabled, data.visible);
        const restored = WidgetOrder.combineClocks(split, order, timeId, dateId);
        compare(restored, original);
    }

    function test_sparseSettingsAndExplicitPartner() {
        const original = fixture({});
        const split = WidgetOrder.splitClock(original, describe(original), timeId, dateId);
        verify(split);
        compare(split.instances[timeId].settings.clickAction, "calendar");
        const moved = WidgetOrder.transferred(split, describe(split), "center", dateId, "end");
        const hidden = WidgetOrder.setClockVisible(moved, describe(moved), dateId, false);
        compare(hidden.layouts, moved.layouts);
        verify(hidden.instances[timeId].enabled);
        verify(!hidden.instances[dateId].enabled);
        const revived = WidgetOrder.setClockVisible(hidden, describe(hidden), dateId, true);
        compare(revived, moved);

        hidden.instances.otherDate = {componentId: clock, enabled: true, settings: {displayMode: "date"}};
        hidden.layouts.bars.main.regions.start.push("otherDate");
        hidden.instances[dateId].settings.customDateFormat = "yyyy/dd";
        hidden.instances[dateId].settings.dateStyle = "custom";
        hidden.instances[dateId].settings.clickAction = "time-settings";
        hidden.instances[dateId].settings.sharedCalendars = ["659a6149-c4ad-4397-8348-944359540a95"];
        const order = describe(hidden);
        const peers = WidgetOrder.clockPeers(order, timeId);
        compare(peers.map(row => row.id), ["otherDate", dateId]);
        compare(peers.map(row => row.region), ["start", "end"]);
        compare(peers.map(row => row.position), [1, 1]);
        const byTime = WidgetOrder.combineClocks(hidden, order, timeId, dateId);
        compare(byTime.layouts.bars.main.regions, {start: ["otherDate"], center: ["other", timeId], end: []});
        compare(byTime.instances[timeId].settings.dateStyle, "custom");
        compare(byTime.instances[timeId].settings.customDateFormat, "yyyy/dd");
        compare(byTime.instances[timeId].settings.clickAction, "calendar");
        compare(byTime.instances[timeId].settings.sharedCalendars, []);
        const byDate = WidgetOrder.combineClocks(hidden, order, dateId, timeId);
        compare(byDate.layouts.bars.main.regions, {start: ["otherDate"], center: ["other"], end: [dateId]});
        compare(byDate.instances[dateId].settings.clickAction, "time-settings");
        compare(byDate.instances[dateId].settings.sharedCalendars, hidden.instances[dateId].settings.sharedCalendars);
        verify(!byDate.instances[dateId].enabled);
        verify(!byDate.instances[timeId]);
        for (const result of [byTime, byDate]) {
            compare(result.instances.otherDate, hidden.instances.otherDate);
            compare(result.instances.remote, hidden.instances.remote);
            compare(result.layouts.bars.remote, original.layouts.bars.remote);
            compare(result.layouts.bars.main.outputs, original.layouts.bars.main.outputs);
        }
    }

    function test_unsupportedAndStaleOperations() {
        const original = fixture({});
        const order = describe(original);
        compare(WidgetOrder.splitClock(original, order, timeId, timeId), null);
        compare(WidgetOrder.splitClock(original, order, timeId, "invalid"), null);
        const freshId = TimeWidgetSettings.newInstanceId();
        const split = WidgetOrder.splitClock(original, order, timeId, freshId);
        verify(split);
        const both = describe(split);
        compare(WidgetOrder.splitClock(split, both, timeId, dateId), null);
        compare(WidgetOrder.combineClocks(split, both, timeId, timeId), null);
        compare(WidgetOrder.combineClocks(split, both, timeId, "remote"), null);
        compare(WidgetOrder.combineClocks(split, both, timeId, "other"), null);
        compare(WidgetOrder.setClockVisible(split, both, timeId, true), null);
        ++split.revision;
        compare(WidgetOrder.combineClocks(split, both, timeId, freshId), null);
        split.components[clock].enabled = false;
        compare(WidgetOrder.setClockVisible(split, describe(split), timeId, false), null);
        split.components[clock].enabled = true;
        split.components.other.packageDigest = "dormant";
        const dormant = describe(split);
        verify(dormant.protectedLayout);
        compare(WidgetOrder.clockPeers(dormant, timeId), []);
        compare(WidgetOrder.combineClocks(split, dormant, timeId, freshId), null);
    }
}
