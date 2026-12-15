pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import "../../src/settings" as Settings
import "../../src/settings/KeyboardLayouts.js" as Layouts

TestCase {
    id: suite
    name: "KeyboardLayouts"
    when: windowShown

    function values(extra = {}) {
        const fields = Object.assign({
            layout: "us", variant: "", options: "caps:escape", rules: "", model: "", file: ""
        }, extra);
        const result = {};
        for (const key in fields)
            result["hyprland.input.kb_" + key] = fields[key];
        return result;
    }

    Component {
        id: fixture
        ApplicationWindow {
            id: win
            visible: true
            width: 930
            height: 730
            property alias editor: dialog
            property var requests: []
            Settings.KeyboardLayoutsDialog {
                id: dialog
                allValues: suite.values()
                writable: true
                busy: false
                pendingInput: false
                pendingCategory: false
                applied: true
                errorMessage: ""
                onSaveRequested: values => {
                    win.requests.push(values);
                    busy = true;
                }
            }
        }
    }

    function open(extra = {}, small = false) {
        const win = createTemporaryObject(fixture, suite, small ? {width: 620, height: 480} : {});
        verify(win);
        win.editor.allValues = values(extra);
        win.editor.open();
        tryCompare(win.editor, "opened", true);
        waitForPolish(win);
        return win;
    }

    function openKeyboard(overrides, globals = {}) {
        const win = createTemporaryObject(fixture, suite);
        const d = win.editor;
        d.deviceMode = true;
        d.allValues = values(globals);
        d.device = {id: "external", selector: "usb-keyboard", kind: "keyboard", overrides: overrides};
        d.open();
        tryCompare(d, "opened", true);
        waitForPolish(win);
        return d;
    }

    function control(dialog, id) {
        const item = findChild(dialog.contentItem, id) || findChild(dialog.footer, id);
        verify(!!item, id);
        return item;
    }

    function click(dialog, id) {
        const item = control(dialog, id);
        verify(item.visible && item.enabled, id);
        waitForPolish(item.Window.window);
        mouseClick(item);
    }

    function search(dialog, text) {
        click(dialog, "addKeyboardLayout");
        verify(dialog.adding);
        const field = control(dialog, "layoutSearch");
        field.text = text;
        tryVerify(() => !!dialog.selection, 1000, text);
    }

    function test_selectOrderShortcutAndSave() {
        const win = open();
        const d = win.editor;
        compare(d.rows.length, 1);
        verify(!d.canSave);
        verify(!control(d, "layoutRemove-0").enabled);
        search(d, "german");
        compare(d.selection.code, "de");
        compare(d.preview.keys.AD06.base, "z");
        click(d, "confirmAddLayout");
        search(d, "us dvorak");
        compare(d.selection.variant, "dvorak");
        compare(d.selection.code, "us");
        click(d, "confirmAddLayout");
        compare(d.candidate.layout, "us,de,us");
        compare(d.candidate.variant, ",,dvorak");
        click(d, "layoutUp-2");
        compare(d.candidate.variant, ",dvorak,");
        click(d, "layoutDown-1");
        click(d, "layoutRemove-0");
        compare(d.candidate.layout, "de,us");
        compare(d.candidate.variant, ",dvorak");
        const shortcut = control(d, "layoutShortcut");
        shortcut.activated(1);
        compare(d.candidate.options, "caps:escape,grp:alt_shift_toggle");
        compare(win.requests.length, 0);
        click(d, "saveKeyboardLayouts");
        compare(win.requests.length, 1);
        compare(win.requests[0], {
            "hyprland.input.kb_layout": "de,us",
            "hyprland.input.kb_variant": ",dvorak",
            "hyprland.input.kb_options": "caps:escape,grp:alt_shift_toggle"
        });
        verify(!d.canSave);
        d.allValues = Object.assign({}, d.allValues, win.requests[0]);
        d.busy = false;
        tryCompare(d, "visible", false);
    }

    function test_smallWindowAndLimit() {
        const win = open({layout: "us,de,fr,es"}, true);
        const d = win.editor;
        verify(!control(d, "addKeyboardLayout").enabled);
        d.move(3, 0);
        compare(d.candidate.layout, "es,us,de,fr");
        verify(d.height <= win.height);
        for (const id of ["saveKeyboardLayouts", "cancelKeyboardLayouts"]) {
            const item = control(d, id);
            const pt = item.mapToItem(win.contentItem, 0, 0);
            verify(pt.y >= 0 && pt.y + item.height <= win.height, id);
        }
        click(d, "cancelKeyboardLayouts");
        compare(win.requests.length, 0);
        d.open();
        tryCompare(d, "opened", true);
        compare(d.rows[0].code, "us");
        verify(!d.changed);
    }

    function test_customAndUnsupported_data() {
        return [
            {tag: "custom file", extra: {file: "/tmp/special.xkb"}},
            {tag: "custom rules", extra: {rules: "private"}},
            {tag: "unknown", extra: {layout: "local-only"}},
            {tag: "orphan variant", extra: {variant: ",dvorak"}},
            {tag: "oversize", extra: {layout: "us,de,gb,es,fr"}}
        ];
    }

    function test_customAndUnsupported(data) {
        const win = open(data.extra);
        const d = win.editor;
        verify(d.blocked.length > 0);
        verify(!d.canSave);
        compare(d.preview, null);
        d.save();
        compare(win.requests.length, 0);
    }

    function test_noLossAndStaleChanges() {
        const saved = {layout: "us,de", options: "grp:win_space_toggle,caps:escape,grp:alt_shift_toggle,compose:ralt"};
        const win = open(saved);
        const d = win.editor;
        d.move(1, 0);
        compare(d.patch, {"hyprland.input.kb_layout": "de,us"});
        d.shortcut = "";
        compare(d.candidate.options, "caps:escape,compose:ralt");
        d.pendingInput = true;
        verify(!d.canSave);
        d.pendingInput = false;
        d.pendingCategory = true;
        verify(!d.canSave);
        d.pendingCategory = false;
        verify(d.canSave);
        d.allValues = values({layout: "fr"});
        verify(!d.canSave);
        d.save();
        compare(win.requests.length, 0);
    }

    function test_searchAndCancel() {
        const win = open({layout: "us,de"});
        const d = win.editor;
        search(d, "bepo");
        compare(d.selection.code, "fr");
        const field = control(d, "layoutSearch");
        field.text = "never-matches-layout";
        compare(d.selection, null);
        verify(!d.canAdd);
        field.text = "de";
        verify(d.selection?.code !== "de" || !!d.selection.variant);
        click(d, "cancelKeyboardLayouts");
        verify(!d.adding && !d.changed);
        compare(win.requests.length, 0);
    }

    function test_failedSaveRetainsDraft() {
        const win = open({layout: "us,de", variant: ",nodeadkeys"});
        const d = win.editor;
        d.move(0, 1);
        d.save();
        d.errorMessage = "Cannot apply";
        d.busy = false;
        tryCompare(d, "failure", "Cannot apply");
        verify(d.opened && d.canSave);
        compare(d.candidate.variant, "nodeadkeys,");
    }

    function test_deviceKeepsExplicitDefaultsAndIndependentOptions() {
        const d = openKeyboard({}, {variant: "dvorak", options: "grp:alt_shift_toggle"});
        verify(!d.changed);
        compare(d.rows[0].variant, "dvorak");
        click(d, "inheritDeviceOptions");
        compare(d.overrides, {kb_options: "grp:alt_shift_toggle"});
        control(d, "layoutShortcut").activated(0);
        compare(d.overrides, {kb_options: ""});
        verify(d.canSave);
        click(d, "inheritDeviceLayouts");
        compare(d.overrides.kb_variant, "dvorak");
        search(d, "us");
        click(d, "confirmAddLayout");
        click(d, "layoutRemove-0");
        compare(d.overrides, {kb_layout: "us", kb_variant: "", kb_options: ""});
        compare(d.candidate.variant, "");
        click(d, "inheritDeviceLayouts");
        compare(d.overrides, {kb_options: ""});
        compare(d.rows[0].variant, "dvorak");
        click(d, "inheritDeviceLayouts");
        click(d, "inheritDeviceOptions");
        compare(d.overrides, {kb_layout: "us", kb_variant: ""});
        compare(d.candidate.options, "grp:alt_shift_toggle");
        verify(d.canSave);
    }

    function test_devicePreservesPartialOverridesAndLocalRemaps() {
        const local = {kb_layout: "de,us", kb_options: "caps:escape,grp:alt_shift_toggle,compose:ralt"};
        const d = openKeyboard(local, {layout: "fr,us", variant: ",intl"});
        verify(!d.changed);
        compare(d.rows[1].variant, "intl");
        control(d, "layoutShortcut").activated(0);
        compare(d.overrides, {kb_layout: "de,us", kb_options: "caps:escape,compose:ralt"});
        d.move(1, 0);
        compare(d.overrides.kb_variant, "intl,");
        compare(d.device.overrides, local);
        verify(d.canSave);
    }

    function test_deviceRejectsStaleProfileAndGlobalChanges() {
        const d = openKeyboard({});
        click(d, "inheritDeviceLayouts");
        verify(d.canSave);
        d.allValues = values({layout: "de"});
        verify(!d.canSave);
        d.allValues = values();
        verify(d.canSave);
        d.device = Object.assign({}, d.device, {id: "different"});
        verify(!d.canSave);
        d.device = null;
        verify(!d.canSave);
    }

    function test_customKeymapAndOversizedDeviceOptions() {
        for (const overrides of [{}, {kb_file: "/custom.xkb"}, {kb_file: "", kb_rules: "custom"}]) {
            const d = openKeyboard(overrides, {file: "/global.xkb"});
            verify(!control(d, "inheritDeviceLayouts").enabled);
            verify(!control(d, "inheritDeviceOptions").enabled);
            compare(d.preview, null);
            verify(!d.canSave);
            d.reject();
        }
        const d = openKeyboard({kb_file: ""}, {file: "/global.xkb", options: "caps:escape,".repeat(22)});
        verify(!d.blocked);
        click(d, "inheritDeviceOptions");
        verify(d.validationError.includes("256"));
        verify(!d.canSave);
        click(d, "inheritDeviceOptions");
        verify(!d.changed);
    }
}
