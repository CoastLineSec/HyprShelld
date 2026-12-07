import QtQml
import QtTest
import "../../src/qml/HyprShelld/Dock/DockApplicationModel.js" as Model

TestCase {
    name: "DockApplications"

    readonly property string settingsId: "shell.Settings.desktop"
    readonly property var editor: ({id: "com.example.Editor", name: "Editor", icon: "edit", startupClass: "EditMain"})
    readonly property var meter: ({id: "meter", name: "Meter"})

    function project(windows, pins, entries, keys) {
        return Model.project(windows, Model.indexEntries(entries), pins, settingsId, "Settings", keys);
    }

    function test_groupingAndPinLifetime() {
        const keys = Model.anonymousKeys();
        const first = {appId: "com.example.Editor"};
        const second = {appId: "EditMain"};
        const dialog = {appId: "Ignored", parent: first};
        const settings = {appId: "shell.Settings"};
        const windows = [first, second, dialog, settings];
        const entries = [editor, meter];
        const editId = editor.id + ".desktop";
        const run = project(windows, ["meter.desktop"], entries, keys);
        compare(run.map(row => row.desktopId), [settingsId, "meter.desktop", editId]);
        verify(run[0].fixed);
        compare(run[0].windows, [settings]);
        compare(run[2].windows, [first, second]);
        verify(!run[2].pinned);
        compare(run[2].iconName, "edit");

        const pin = project(windows, [editId, "meter.desktop"], entries, keys);
        compare(pin.map(row => row.desktopId), [settingsId, editId, "meter.desktop"]);
        compare(pin[1].key, run[2].key);
        verify(pin[1].pinned);
        compare(pin[1].windows.length, 2);

        const closed = project([], [editId], entries, keys);
        compare(closed[1].windows.length, 0);
        compare(project([first], [], entries, keys)[1].key, run[2].key);
        compare(project([], [], entries, keys).length, 1);
    }

    function test_matchAppIdAndClassWithoutGuessingByTitle() {
        const duplicateClass = {id: "other", name: "Other", startupClass: "EditMain"};
        const hidden = {id: "hidden", noDisplay: true};
        const catalog = Model.indexEntries([editor, meter, duplicateClass, hidden, {id: "METER"}]);
        compare(Model.matchEntry(editor.id, catalog), editor);
        compare(Model.matchEntry(editor.id + ".desktop", catalog), editor);
        compare(Model.matchEntry(editor.id.toUpperCase(), catalog), editor);
        compare(Model.matchEntry("EditMain", catalog), null);
        compare(Model.matchEntry("MeTeR", catalog), null);
        compare(Model.matchEntry("hidden", catalog), null);
        compare(Model.matchEntry("meter", catalog), meter);
        const first = {title: "Editor", appId: "missing"};
        const second = {title: "Editor", appId: ""};
        const third = {title: "Editor", appId: ""};
        const keys = Model.anonymousKeys();
        const rows = project([first, second, third], [], [editor], keys);
        compare(rows.map(row => row.desktopId), [settingsId, "", "", ""]);
        verify(rows[2].key !== rows[3].key);
        compare(project([third], [], [editor], keys)[1].key, rows[3].key);
    }

    Component {
        id: lateIdentity
        QtObject {
            property QtObject window: QtObject {
                property string appId: ""
                property string title: "Starting"
                property var parent: null
            }
            readonly property var keys: Model.anonymousKeys()
            readonly property var catalog: Model.indexEntries([{id: "late", name: "Late App"}])
            readonly property var rows: Model.project([window], catalog, [], "settings.desktop", "Settings", keys)
        }
    }

    function test_windowPublishesItsAppIdAfterMapping() {
        const source = createTemporaryObject(lateIdentity, this);
        verify(source !== null);
        compare(source.rows.length, 2);
        compare(source.rows[1].desktopId, "");
        compare(source.rows[1].label, "Starting");
        source.window.appId = "late";
        tryVerify(() => source.rows[1].desktopId === "late.desktop");
        compare(source.rows[1].label, "Late App");
    }

    function test_focusExistingAndCycle() {
        const calls = [];
        const first = {activate: () => calls.push(0), activated: false};
        const second = {activate: () => calls.push(1), activated: false};
        verify(!Model.activateNext([]));
        verify(Model.activateNext([first, second]));
        first.activated = true;
        verify(Model.activateNext([first, second]));
        first.activated = false;
        second.activated = true;
        verify(Model.activateNext([first, second]));
        compare(calls, [0, 1, 0]);
    }
}
