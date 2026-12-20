import "../../src/settings" as Settings
import QtQuick
import QtQuick.Window
import QtTest

TestCase {
    function json(value) {
        return JSON.stringify(value);
    }

    function minimalDevice(id, selector, kind) {
        return {
            "id": id,
            "selector": selector,
            "kind": kind || "other",
            "enabled": true,
            "overrides": {
            }
        };
    }

    function completeOverrides() {
        return {
            "sensitivity": 0.25,
            "accel_profile": "adaptive",
            "rotation": 90,
            "kb_file": "",
            "kb_layout": "us,de",
            "kb_variant": "intl,",
            "kb_options": "caps:escape",
            "kb_rules": "evdev",
            "kb_model": "pc105",
            "repeat_rate": 30,
            "repeat_delay": 450,
            "natural_scroll": true,
            "tap_button_map": "lrm",
            "numlock_by_default": true,
            "resolve_binds_by_sym": true,
            "disable_while_typing": true,
            "clickfinger_behavior": true,
            "middle_button_emulation": true,
            "tap_to_click": true,
            "tap_and_drag": true,
            "drag_lock": 2,
            "left_handed": true,
            "scroll_method": "on_button_down",
            "scroll_button": 274,
            "scroll_button_lock": true,
            "scroll_factor": 1.25,
            "transform": 6,
            "region_position": [-12.5, 4],
            "absolute_region_position": true,
            "region_size": [1920, 1080],
            "relative_input": true,
            "active_area_position": [2.5, 3.5],
            "active_area_size": [200, 120],
            "flip_x": true,
            "flip_y": false,
            "drag_3fg": 1,
            "keybinds": false,
            "share_states": 2,
            "release_pressed_on_close": true
        };
    }

    function configure(page, records) {
        page.inputDevicesProjectionAvailable = false;
        page.serviceAvailable = true;
        page.writable = true;
        page.catalogAvailable = true;
        page.inputDevicesAvailable = true;
        page.busy = false;
        page.busyOperation = "";
        page.inputDevices = records || [];
        page.revisionToken = "7";
        page.loadState = "normal";
        page.managementState = "managed";
        page.applyState = "current";
        page.requiredActivation = "none";
        page.confirmationState = "idle";
        page.inputDevicesErrorName = "";
        page.inputDevicesErrorMessage = "";
        page.sharedErrorName = "";
        page.sharedErrorMessage = "";
        page.retryApplyAvailable = false;
        page.recoveryAvailable = false;
        page.sharedMutationBusy = false;
        page.sharedApplySafe = true;
        page.inputDevicesProjectionAvailable = true;
        page.reviewProjection();
    }

    function compareMinimumTarget(item, name) {
        verify(item !== null, name + " must exist");
        verify(item.implicitHeight >= 44, name + " must be at least 44px");
    }

    function test_allPinnedDeviceOverridesAreExposedAndTyped() {
        const window = createTemporaryObject(pageComponent, this);
        verify(window !== null);
        const page = window.page;
        const expected = ["sensitivity", "accel_profile", "rotation", "kb_file", "kb_layout", "kb_variant", "kb_options", "kb_rules", "kb_model", "repeat_rate", "repeat_delay", "natural_scroll", "tap_button_map", "numlock_by_default", "resolve_binds_by_sym", "disable_while_typing", "clickfinger_behavior", "middle_button_emulation", "tap_to_click", "tap_and_drag", "drag_lock", "left_handed", "scroll_method", "scroll_button", "scroll_button_lock", "scroll_factor", "transform", "region_position", "absolute_region_position", "region_size", "relative_input", "active_area_position", "active_area_size", "flip_x", "flip_y", "drag_3fg", "keybinds", "share_states", "release_pressed_on_close"].sort();
        const actual = page.overrideDefinitions.map((item) => {
            return item.key;
        }).sort();
        compare(actual.length, 39);
        compare(json(actual), json(expected));
        compare(new Set(actual).size, actual.length);
        for (const definition of page.overrideDefinitions) {
            verify(["keyboard", "pointer", "tablet", "compatibility"].includes(definition.group), definition.key);
            verify(["boolean", "integer", "number", "string", "enum", "vector2"].includes(definition.type), definition.key);
            verify(definition.title.length > 0, definition.key);
            verify(definition.description.length > 0, definition.key);
            verify(Object.prototype.hasOwnProperty.call(definition, "defaultValue"), definition.key);
        }
    }

    function test_exactPinnedShapeRangesAndNaturalIdentity() {
        const window = createTemporaryObject(pageComponent, this);
        verify(window !== null);
        const page = window.page;
        const complete = minimalDevice("device.complete", "Main Keyboard", "keyboard");
        complete.overrides = completeOverrides();
        compare(page.validateInputDeviceRecord(complete), true);
        compare(page.validateInputDevicesCollection([complete]), true);
        compare(Object.keys(complete.overrides).length, 39);
        const extraRecord = JSON.parse(json(complete));
        extraRecord.extra = true;
        compare(page.validateInputDeviceRecord(extraRecord), false);
        const unknownOverride = JSON.parse(json(complete));
        unknownOverride.overrides.unknown = true;
        compare(page.validateInputDeviceRecord(unknownOverride), false);
        const invalidCases = [["sensitivity", 1.01], ["rotation", 360], ["repeat_rate", 201], ["repeat_delay", 2001], ["drag_lock", 3], ["scroll_button", 301], ["scroll_factor", -0.01], ["transform", 8], ["drag_3fg", -1], ["share_states", 3], ["region_position", [1]], ["active_area_size", [1, "2"]], ["accel_profile", "linear"], ["tap_button_map", "rlm"], ["scroll_method", "wheel"]];
        for (const invalid of invalidCases) {
            const record = JSON.parse(json(complete));
            record.overrides[invalid[0]] = invalid[1];
            compare(page.validateInputDeviceRecord(record), false, invalid[0]);
        }
        const control = JSON.parse(json(complete));
        control.selector = "bad\u0000selector";
        compare(page.validateInputDeviceRecord(control), false);
        const decomposed = JSON.parse(json(complete));
        decomposed.selector = "Cafe\u0301";
        compare(page.validateInputDeviceRecord(decomposed), false);
        compare(page.validateInputDevicesCollection([minimalDevice("device.a", "Main Keyboard", "keyboard"), minimalDevice("device.b", "Main-Keyboard", "keyboard")]), false);
        compare(page.validateInputDevicesCollection([minimalDevice("device.same", "one"), minimalDevice("device.same", "two")]), false);
    }

    function test_orderedCrudOverrideRemovalAndAtomicSave() {
        const window = createTemporaryObject(pageComponent, this);
        verify(window !== null);
        const page = window.page;
        configure(page, [minimalDevice("device.a", "Keyboard One", "keyboard"), minimalDevice("device.b", "Mouse One", "pointer")]);
        tryCompare(page, "projectionInitialized", true);
        compare(page.controlsEnabled, true);
        page.moveInputDevice("device.b", -1);
        compare(page.draftInputDevices[0].id, "device.b");
        page.setInputDeviceField("device.b", "selector", "Mouse Primary");
        page.setInputDeviceField("device.b", "kind", "touchpad");
        page.setInputDeviceField("device.b", "enabled", false);
        page.setInputDeviceOverride("device.b", "sensitivity", true, 0.4);
        page.setInputDeviceOverride("device.b", "region_size", true, [1000, 800]);
        compare(page.draftInputDevices[0].selector, "Mouse Primary");
        compare(page.draftInputDevices[0].overrides.sensitivity, 0.4);
        compare(page.draftInputDevices[0].overrides.region_size[1], 800);
        compare(page.deviceExample(page.draftInputDevices[0]), "hl.device({name = \"Mouse Primary\", enabled = false, " + "region_size = {1000, 800}, sensitivity = 0.4})");
        page.setInputDeviceOverride("device.b", "sensitivity", false, undefined);
        compare(Object.prototype.hasOwnProperty.call(page.draftInputDevices[0].overrides, "sensitivity"), false);
        page.addInputDevice();
        verify(/^device-[1-9][0-9]*$/.test(page.editingDeviceId));
        compare(page.draftInputDevices.length, 3);
        compare(page.validateInputDevicesCollection(page.draftInputDevices), true);
        const addedId = page.editingDeviceId;
        page.closeEditor();
        page.removeInputDevice("device.a");
        compare(page.draftInputDevices.length, 2);
        compare(page.deviceIndex(addedId) >= 0, true);
        compare(page.saveEnabled, true);
        page.submitDraft();
        compare(window.saveSpy.count, 1);
        compare(json(window.saveSpy.signalArguments[0][0]), json(page.submittedInputDevices));
        page.saveSubmitted = false;
        page.externalChangeWhileEditing = false;
        page.resetDraftToDefaults();
        compare(page.draftInputDevices.length, 0);
        compare(page.draftValid, true);
        compare(page.saveEnabled, true);
    }

    function globalKeyboardValues() {
        return {
            "hyprland.input.kb_layout": "us,de",
            "hyprland.input.kb_variant": "dvorak,",
            "hyprland.input.kb_options": "caps:escape,grp:ctrl_shift_toggle",
            "hyprland.input.kb_model": "",
            "hyprland.input.kb_rules": "",
            "hyprland.input.kb_file": ""
        };
    }

    function clickControl(parent, name) {
        const control = findChild(parent, name);
        verify(control && control.visible && control.enabled, name);
        waitForPolish(control.Window.window);
        mouseClick(control);
    }

    function configureKeyboardPicker(page) {
        const usb = minimalDevice("device.usb", "USB Keyboard", "keyboard");
        usb.enabled = false;
        usb.overrides = {kb_layout: "de", repeat_rate: 32};
        const travel = minimalDevice("device.travel", "travel-board", "keyboard");
        travel.overrides = {numlock_by_default: true};
        configure(page, [usb, travel]);
        page.allValues = globalKeyboardValues();
        page.inputDevicesObservedAtMs = Date.now();
        page.inputDeviceInventoryDigest = "a".repeat(64);
        page.inputDeviceProjectionRevisionToken = page.revisionToken;
        page.inputDeviceProjectionInventoryDigest = page.inputDeviceInventoryDigest;
        page.savedInputDevices = [
            {id: usb.id, selector: usb.selector, matchState: "observed", observedKind: "keyboard",
                configuredKind: "keyboard", configuredEnabled: false, overrideCount: 2},
            {id: travel.id, selector: travel.selector, matchState: "not-observed", observedKind: null,
                configuredKind: "keyboard", configuredEnabled: true, overrideCount: 1}
        ];
        page.connectedInputDevices = [
            {sessionSelector: "USB-Keyboard", observedKind: "keyboard", activeKeymap: "German",
                savedDeviceId: usb.id, savedSettingsState: "matched",
                configuredKind: "keyboard", configuredEnabled: false, overrideCount: 2},
            {sessionSelector: "external-keyboard-2", observedKind: "keyboard", activeKeymap: "French",
                savedDeviceId: null, savedSettingsState: "not-saved",
                configuredKind: null, configuredEnabled: null, overrideCount: null},
            {sessionSelector: "mouse", observedKind: "pointer", activeKeymap: null,
                savedDeviceId: null, savedSettingsState: "not-saved",
                configuredKind: null, configuredEnabled: null, overrideCount: null}
        ];
        page.inputDeviceProjectionAvailable = true;
        page.inputDeviceDiscoveryAvailable = true;
    }

    function openKeyboardPicker(page) {
        clickControl(page, "chooseKeyboardButton");
        const dialog = findChild(page, "keyboardProfilePicker");
        verify(dialog);
        tryCompare(dialog, "opened", true);
        waitForPolish(page.Window.window);
        return dialog;
    }

    function test_readOnlyProfilesKeepInventoryWithoutOfferingTakeover() {
        const window = createTemporaryObject(pageComponent, this);
        const page = window.page;
        configureKeyboardPicker(page);
        page.managementState = "unmanaged";
        const status = findChild(page, "inputDevicesStatusMessage");
        const takeover = findChild(page, "inputDevicesOpenDisplaysButton");
        verify(takeover.visible && takeover.enabled);
        verify(status.text.includes("takeover"));
        page.writable = false;
        page.retryApplyAvailable = true;
        page.recoveryAvailable = true;
        verify(status.visible && status.text.includes("read-only"));
        verify(!status.text.includes("takeover"));
        verify(!takeover.visible && !takeover.enabled);
        verify(!findChild(page, "retryApplyInputDevicesButton").visible);
        verify(!findChild(page, "recoverInputDevicesButton").visible);
        verify(!findChild(page, "addInputDeviceButton").enabled);
        verify(!findChild(page, "saveInputDevicesButton").enabled);
        verify(findChild(page, "refreshInputDevicesButton").enabled);
        compare(page.connectedKeyboards.length, 2);
        compare(findChild(page, "keyboardConnectionStatus0").text, "Connected");
        compare(findChild(page, "keyboardConnectionStatus1").text, "Offline");
        page.writable = true;
        verify(takeover.visible && takeover.enabled);
        compare(window.saveSpy.count, 0);
    }

    function test_keyboardPickerOpensMatchedAndOfflineProfilesWithoutChanges() {
        const window = createTemporaryObject(pageComponent, this);
        const page = window.page;
        configureKeyboardPicker(page);
        compare(findChild(page, "keyboardConnectionStatus0").text, "Connected");
        compare(findChild(page, "keyboardConnectionStatus1").text, "Offline");
        compareMinimumTarget(findChild(page, "chooseKeyboardButton"), "Choose keyboard");
        const picker = openKeyboardPicker(page);
        verify(!findChild(picker.contentItem, "chooseConnectedKeyboard-mouse"));
        const matched = findChild(picker.contentItem, "chooseConnectedKeyboard-USB-Keyboard");
        verify(matched.Accessible.name.includes("USB-Keyboard"));
        verify(matched.Accessible.name.includes("Disabled"));
        clickControl(picker.contentItem, "chooseConnectedKeyboard-USB-Keyboard");
        tryCompare(picker, "visible", false);
        compare(page.editingDevice, page.inputDevices[0]);
        compare(page.editingDevice.selector, "USB Keyboard");
        verify(!page.editingDevice.enabled);
        clickControl(page, "closeInputDeviceEditorButton");
        openKeyboardPicker(page);
        clickControl(picker.contentItem, "chooseSavedKeyboard-device.travel");
        tryCompare(picker, "visible", false);
        compare(page.editingDevice, page.inputDevices[1]);
        verify(!page.draftDirty);
        compare(window.saveSpy.count, 0);
    }

    function test_keyboardPickerReusesUnsavedKeyboardWithoutCopyingActiveKeymap() {
        const window = createTemporaryObject(pageComponent, this);
        const page = window.page;
        configureKeyboardPicker(page);
        const picker = openKeyboardPicker(page);
        clickControl(picker.contentItem, "chooseConnectedKeyboard-external-keyboard-2");
        tryCompare(picker, "visible", false);
        const id = page.editingDeviceId;
        verify(page.validStableId(id));
        compare(page.editingDevice, minimalDevice(id, "external-keyboard-2", "keyboard"));
        verify(page.saveEnabled);
        page.setInputDeviceOverride(id, "repeat_rate", true, 40);
        clickControl(page, "closeInputDeviceEditorButton");
        openKeyboardPicker(page);
        clickControl(picker.contentItem, "chooseConnectedKeyboard-external-keyboard-2");
        tryCompare(picker, "visible", false);
        compare(page.editingDeviceId, id);
        compare(page.editingDevice.overrides, {repeat_rate: 40});
        compare(page.draftInputDevices.length, 3);
        compare(page.draftInputDevices.slice(0, 2), page.inputDevices);
        compare(window.saveSpy.count, 0);
    }

    function test_keyboardPickerRefreshAndCancelPreserveDraft() {
        const window = createTemporaryObject(pageComponent, this);
        const page = window.page;
        configureKeyboardPicker(page);
        page.setInputDeviceOverride("device.travel", "repeat_rate", true, 40);
        const before = json(page.draftInputDevices);
        let requests = 0;
        page.refreshConnectedInputDevicesRequested.connect(() => ++requests);
        const picker = openKeyboardPicker(page);
        compare(requests, 1);
        clickControl(picker.footer, "refreshKeyboardProfilesButton");
        compare(requests, 2);
        page.inputDeviceDiscoveryBusy = true;
        verify(!findChild(picker.footer, "refreshKeyboardProfilesButton").enabled);
        page.inputDeviceDiscoveryAvailable = false;
        page.inputDevicesObservedAtMs = 0;
        page.connectedInputDevices = [];
        page.inputDeviceInventoryDigest = "";
        page.inputDeviceProjectionInventoryDigest = "";
        page.savedInputDevices = page.savedInputDevices.map(record =>
            Object.assign({}, record, {matchState: "inventory-unavailable", observedKind: null}));
        page.inputDeviceDiscoveryBusy = false;
        clickControl(picker.footer, "cancelKeyboardPickerButton");
        tryCompare(picker, "visible", false);
        compare(requests, 2);
        compare(findChild(page, "keyboardConnectionStatus0").text, "Unknown");
        compare(findChild(page, "keyboardConnectionStatus1").text, "Unknown");
        verify(!page.editorActive && page.saveEnabled);
        compare(json(page.draftInputDevices), before);
        compare(window.saveSpy.count, 0);
    }

    function test_keyboardPickerRejectsStaleSelectionsAndTypeCollisions() {
        const window = createTemporaryObject(pageComponent, this);
        const page = window.page;
        configureKeyboardPicker(page);
        const picker = openKeyboardPicker(page);
        const [existing, fresh] = picker.choices;
        const original = page.connectedInputDevices;
        page.inputDeviceDiscoveryBusy = true;
        picker.selected(fresh);
        page.inputDeviceDiscoveryBusy = false;
        page.inputDeviceProjectionInventoryDigest = "b".repeat(64);
        picker.selected(fresh);
        page.inputDeviceProjectionInventoryDigest = page.inputDeviceInventoryDigest;
        page.inputDeviceProjectionRevisionToken = "6";
        picker.selected(existing);
        page.inputDeviceProjectionRevisionToken = page.revisionToken;
        page.connectedInputDevices = [original[0]];
        picker.selected(fresh);
        page.connectedInputDevices = [Object.assign({}, original[1], {savedSettingsState: "kind-mismatch"})];
        verify(!picker.choices[0].enabled);
        picker.selected(fresh);
        verify(!page.editorActive && !page.draftDirty && picker.opened);
        page.connectedInputDevices = original;
        page.removeInputDevice(existing.id);
        picker.selected(existing);
        verify(!page.editorActive && picker.opened);
        compare(page.draftInputDevices.length, 1);
        compare(window.saveSpy.count, 0);
    }

    function test_keyboardPickerRecognizesManualDraftNamesAndConflicts() {
        const page = createTemporaryObject(pageComponent, this).page;
        configureKeyboardPicker(page);
        const manual = minimalDevice("manual", "external keyboard 2", "pointer");
        page.draftInputDevices = page.draftInputDevices.concat([manual]);
        const picker = openKeyboardPicker(page);
        verify(!picker.choices[1].enabled);
        page.setInputDeviceField(manual.id, "kind", "keyboard");
        compare(picker.choices[1].id, manual.id);
        verify(picker.choices[1].enabled);
        page.draftInputDevices = page.draftInputDevices.concat([
            minimalDevice("duplicate", "external-keyboard-2", "keyboard")
        ]);
        verify(!picker.choices[1].enabled);
        page.removeInputDevice("duplicate");
        clickControl(picker.contentItem, "chooseConnectedKeyboard-external-keyboard-2");
        compare(page.editingDevice.id, manual.id);
        compare(page.editingDevice.selector, manual.selector);
        compare(page.draftInputDevices.length, 3);
    }

    function test_keyboardPickerNavigatesLongListWithoutPointer() {
        const window = createTemporaryObject(pageComponent, this, {width: 480, height: 480});
        const page = window.page;
        configureKeyboardPicker(page);
        page.connectedInputDevices = Array.from({length: 30}, (_, i) => ({
            observedKind: "keyboard", sessionSelector: "keyboard-" + i, savedSettingsState: "not-saved"
        }));
        const picker = openKeyboardPicker(page);
        const list = findChild(picker.contentItem, "keyboardProfileList");
        tryVerify(() => list.activeFocus);
        keyClick(Qt.Key_End);
        tryCompare(list, "currentIndex", 30);
        keyClick(Qt.Key_Up);
        tryCompare(list, "currentIndex", 29);
        tryVerify(() => list.contentY > 0 && list.currentItem.y >= list.contentY
            && list.currentItem.y + list.currentItem.height <= list.contentY + list.height + 1);
        keyClick(Qt.Key_Return);
        tryCompare(picker, "visible", false);
        compare(page.editingDevice.selector, "keyboard-29");
        compare(window.saveSpy.count, 0);
    }

    function openLayouts(page) {
        clickControl(page, "deviceKeyboardLayouts");
        const dialog = findChild(page, "deviceKeyboardLayoutsDialog");
        verify(dialog);
        tryCompare(dialog, "opened", true);
        return dialog;
    }

    function test_keyboardLayoutsUpdateOnlySelectedDraftAndAcceptNativeReadback() {
        const window = createTemporaryObject(pageComponent, this);
        const page = window.page;
        const laptop = minimalDevice("device.laptop", "Laptop", "keyboard");
        const usb = minimalDevice("device.usb", "USB Keyboard", "keyboard");
        const mouse = minimalDevice("device.mouse", "Mouse", "pointer");
        laptop.overrides = {kb_layout: "fr", kb_variant: ""};
        usb.overrides = {repeat_rate: 30};
        page.allValues = globalKeyboardValues();
        configure(page, [laptop, usb, mouse]);
        page.openInputDevice(mouse.id);
        verify(!findChild(page, "deviceKeyboardLayouts").visible);
        page.openInputDevice(usb.id);
        const dialog = openLayouts(page);
        const body = dialog.contentItem;
        const shortcut = findChild(body, "layoutShortcut");
        verify(findChild(body, "inheritDeviceLayouts").checked);
        verify(findChild(body, "inheritDeviceOptions").checked);
        verify(!findChild(body, "layoutUp-1").enabled);
        clickControl(body, "inheritDeviceLayouts");
        clickControl(body, "layoutUp-1");
        verify(!shortcut.enabled);
        clickControl(body, "inheritDeviceOptions");
        verify(shortcut.enabled);
        const altShift = shortcut.model.findIndex(item => item.id === "grp:alt_shift_toggle");
        verify(altShift >= 0);
        shortcut.activated(altShift);
        clickControl(dialog.footer, "applyDeviceKeyboardLayouts");
        tryCompare(dialog, "visible", false);
        compare(window.saveSpy.count, 0);
        compare(page.allValues, globalKeyboardValues());
        compare(page.inputDevices[1].overrides, {repeat_rate: 30});
        // Native maps return keys alphabetically, irrespective of edit order.
        const updated = {
            enabled: true, id: usb.id, kind: "keyboard",
            overrides: {
                kb_layout: "de,us",
                kb_options: "caps:escape,grp:alt_shift_toggle",
                kb_variant: ",dvorak",
                repeat_rate: 30
            },
            selector: usb.selector
        };
        const expected = [laptop, updated, mouse];
        compare(page.draftInputDevices, expected);
        clickControl(page, "closeInputDeviceEditorButton");
        verify(page.saveEnabled);
        page.submitDraft();
        compare(window.saveSpy.count, 1);
        compare(window.saveSpy.signalArguments[0][0], expected);
        page.inputDevices = expected;
        page.revisionToken = "8";
        page.reviewProjection();
        verify(!page.saveSubmitted && !page.externalChangeWhileEditing && !page.draftDirty);
        compare(page.synchronizedRevisionToken, "8");
    }

    function test_keyboardSummaryTracksKeymapAndPartialInheritance() {
        const page = createTemporaryObject(pageComponent, this).page;
        const usb = minimalDevice("device.usb", "External", "keyboard");
        page.allValues = Object.assign(globalKeyboardValues(), {"hyprland.input.kb_file": "/global.xkb"});
        configure(page, [usb]);
        page.openInputDevice(usb.id);
        const summary = findChild(page, "deviceKeyboardSummary");
        compare(summary.text, "Global keymap file");
        page.setInputDeviceOverride(usb.id, "kb_file", true, "/device.xkb");
        compare(summary.text, "Custom keymap file");
        page.setInputDeviceOverride(usb.id, "kb_file", true, "");
        page.setInputDeviceOverride(usb.id, "kb_variant", true, "intl,");
        compare(summary.text, "Global layouts, device variants · Global options");
    }

    function test_keyboardInheritanceCanBeCancelledOrAppliedWithoutResettingProfile() {
        const window = createTemporaryObject(pageComponent, this);
        const page = window.page;
        const keyboard = minimalDevice("device.usb", "USB Keyboard", "keyboard");
        keyboard.overrides = {
            kb_layout: "de,us", kb_variant: ",intl", kb_options: "grp:alt_shift_toggle",
            numlock_by_default: true, repeat_delay: 350
        };
        page.allValues = globalKeyboardValues();
        configure(page, [keyboard]);
        page.openInputDevice(keyboard.id);
        for (const action of ["cancelKeyboardLayouts", "applyDeviceKeyboardLayouts"]) {
            const dialog = openLayouts(page);
            for (const name of ["inheritDeviceLayouts", "inheritDeviceOptions"]) {
                verify(!findChild(dialog.contentItem, name).checked);
                clickControl(dialog.contentItem, name);
            }
            clickControl(dialog.footer, action);
            tryCompare(dialog, "visible", false);
            if (action === "cancelKeyboardLayouts") {
                verify(!page.draftDirty);
                compare(page.editingDevice, keyboard);
            }
        }
        compare(page.editingDevice.overrides, {numlock_by_default: true, repeat_delay: 350});
        verify(page.saveEnabled);
        compare(window.saveSpy.count, 0);
        compare(page.allValues, globalKeyboardValues());
    }

    function test_externalRevisionConflictPreservesDeviceDraft() {
        const window = createTemporaryObject(pageComponent, this);
        verify(window !== null);
        const page = window.page;
        configure(page, [minimalDevice("device.a", "Original Device", "keyboard")]);
        tryCompare(page, "projectionInitialized", true);
        page.setInputDeviceField("device.a", "selector", "Draft Device");
        page.inputDevices = [minimalDevice("device.a", "External Device", "keyboard")];
        page.revisionToken = "8";
        page.reviewProjection();
        compare(page.externalChangeWhileEditing, true);
        compare(page.draftInputDevices[0].selector, "Draft Device");
        compare(page.controlsEnabled, false);
        verify(page.statusMessage.indexOf("outside this draft") >= 0);
        page.synchronizeDraft();
        compare(page.externalChangeWhileEditing, false);
        compare(page.draftInputDevices[0].selector, "External Device");
    }

    function test_visualPreviewEditorsAndAccessibleTargets() {
        const window = createTemporaryObject(pageComponent, this);
        verify(window !== null);
        const page = window.page;
        const record = minimalDevice("device.keyboard", "Main Keyboard", "keyboard");
        record.overrides = {
            "kb_layout": "us",
            "repeat_rate": 30
        };
        configure(page, [record]);
        tryCompare(page, "projectionInitialized", true);
        wait(0);
        for (const name of ["inputDevicePipelinePreview", "inputDeviceRestartSafetyCard", "inputDeviceCard0"]) {
            verify(findChild(page, name) !== null, name);
        }
        for (const name of ["inputDevicesBackButton", "refreshInputDevicesButton", "addInputDeviceButton", "editInputDeviceButton0", "moveInputDeviceDownButton0", "removeInputDeviceButton0", "saveInputDevicesButton"]) {
            compareMinimumTarget(findChild(page, name), name);
        }
        page.openInputDevice("device.keyboard");
        wait(0);
        for (const name of ["inputDeviceVisualPreview", "inputDeviceIdentityCard", "inputDeviceOverrideExplanationCard", "inputDeviceOverridesGroup_keyboard", "inputDeviceOverridesGroup_pointer", "inputDeviceOverridesGroup_tablet", "inputDeviceOverridesGroup_compatibility", "inputDeviceOverrideRow_kb_layout", "inputDeviceOverrideRow_active_area_size"]) {
            verify(findChild(page, name) !== null, name);
        }
        for (const name of ["closeInputDeviceEditorButton", "inputDeviceSelectorField", "inputDeviceKindSelect", "inputDeviceEnabledSwitch", "inputDeviceOverrideToggle_kb_layout", "inputDeviceScalarControl_kb_layout", "doneEditingInputDeviceButton", "removeEditedInputDeviceButton"]) {
            compareMinimumTarget(findChild(page, name), name);
        }
        page.applyState = "retained";
        page.requiredActivation = "restart";
        verify(page.statusMessage.indexOf("still need staging") >= 0);
        page.desiredStaged = true;
        page.sessionConfigurationState = "staged";
        verify(page.statusMessage.indexOf("staged for your next sign-in") >= 0);
        verify(page.statusMessage.indexOf("not active in this session") >= 0);
        compare(findChild(page, "saveInputDevicesButton").text, "Save device settings");
        page.busyOperation = "input-devices-save";
        page.busy = true;
        verify(page.statusMessage.indexOf("Saving") >= 0);
        page.inputDevicesAvailable = false;
        verify(page.statusMessage.includes("Saving"));
        page.busyOperation = "input-devices-apply";
        verify(page.statusMessage.includes("Applying"));
        page.busy = false;
        verify(page.statusMessage.includes("unavailable"));
    }

    name: "InputDevicesPage"
    when: windowShown

    Component {
        id: pageComponent

        Window {
            property alias page: inputDevicesPage
            property alias saveSpy: inputDevicesSaveSpy

            width: 900
            height: 1000
            visible: true

            Settings.InputDevicesPage {
                id: inputDevicesPage

                anchors.fill: parent
            }

            SignalSpy {
                id: inputDevicesSaveSpy

                target: inputDevicesPage
                signalName: "saveRequested"
            }

        }

    }

}
