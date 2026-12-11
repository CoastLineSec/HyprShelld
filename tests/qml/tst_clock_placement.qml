import QtTest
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
