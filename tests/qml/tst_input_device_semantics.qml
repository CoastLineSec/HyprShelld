import "../../src/settings" as Settings
import QtQuick
import QtQuick.Window
import QtTest

TestCase {
    name: "InputDeviceSemantics"
    when: windowShown

    function createPage(overrides) {
        const window = createTemporaryObject(pageComponent, this);
        verify(window !== null);
        const page = window.page;
        page.inputDevices = [{
            id: "device.test",
            selector: "test-device",
            kind: "other",
            enabled: true,
            overrides: overrides || {}
        }];
        page.inputDevicesProjectionAvailable = true;
        page.reviewProjection();
        tryCompare(page, "projectionInitialized", true);
        compare(page.controlsEnabled, true);
        page.openInputDevice("device.test");
        wait(0);
        return window;
    }

    function focusControl(page, name, scrollName) {
        const control = findChild(page, name);
        verify(control !== null, name);
        const scroll = findChild(page, scrollName || "inputDeviceEditorScrollView");
        verify(scroll !== null);
        const flickable = scroll.contentItem;
        const position = control.mapToItem(flickable.contentItem, 0, 0);
        flickable.contentY = Math.max(0, Math.min(
            position.y - 40, flickable.contentHeight - flickable.height));
        wait(0);
        verify(control.visible, name);
        verify(control.enabled, name);
        control.forceActiveFocus();
        tryCompare(control, "activeFocus", true);
        return control;
    }

    function toggleOverride(page, key) {
        focusControl(page, "inputDeviceOverrideToggle_" + key);
        keyClick(Qt.Key_Space);
        wait(0);
    }

    function acknowledgeSave(window) {
        const page = window.page;
        compare(window.saveSpy.count, 1);
        const saved = JSON.parse(JSON.stringify(
            window.saveSpy.signalArguments[0][0]));
        compare(page.saveSubmitted, true);
        page.inputDevices = saved;
        page.revisionToken = String(Number(page.revisionToken) + 1);
        page.busy = false;
        page.reviewProjection();
        compare(page.saveSubmitted, false);
        compare(page.draftDirty, false);
        compare(JSON.stringify(page.draftInputDevices), JSON.stringify(saved));
        return saved;
    }

    function test_savedEnumsKeepTheirExactValuesAndShowTheirMeanings_data() {
        return [
            { tag: "accel-adaptive", key: "accel_profile", value: "adaptive", index: 1, label: "Adaptive" },
            { tag: "tap-lmr", key: "tap_button_map", value: "lmr", index: 2, label: "Left · Middle · Right" },
            { tag: "drag-lock-sticky", key: "drag_lock", value: 2, label: "Sticky" },
            { tag: "scroll-button", key: "scroll_method", value: "on_button_down", index: 3, label: "Hold button" },
            { tag: "transform-flipped", key: "transform", value: 4, index: 5, label: "Flipped" },
            { tag: "drag-off", key: "drag_3fg", value: 0, label: "Off" },
            { tag: "drag-three", key: "drag_3fg", value: 1, label: "Three fingers" },
            { tag: "drag-four", key: "drag_3fg", value: 2, label: "Four fingers" },
            { tag: "share-never", key: "share_states", value: 0, label: "Never" },
            { tag: "share-always", key: "share_states", value: 1, label: "Always" },
            { tag: "share-except-ime", key: "share_states", value: 2, label: "Except input methods" }
        ];
    }

    function test_savedEnumsKeepTheirExactValuesAndShowTheirMeanings(data) {
        const overrides = {};
        overrides[data.key] = data.value;
        const window = createPage(overrides);
        const page = window.page;
        const control = findChild(page, "inputDeviceEnumControl_" + data.key);
        verify(control !== null);
        compare(control.currentIndex, data.index === undefined ? data.value : data.index);
        compare(control.currentText, data.label);
        compare(page.draftDirty, false);
        compare(page.draftInputDevices[0].overrides[data.key], data.value);
        verify(page.deviceExample(page.draftInputDevices[0])
            .includes(data.key + " = " + page.luaValue(data.value)));
    }

    function test_enumKeyboardSelectionSavesTheDisplayedMeaning_data() {
        return [
            { tag: "accel-flat", key: "accel_profile", steps: 2, value: "flat", label: "Flat" },
            { tag: "tap-lrm", key: "tap_button_map", steps: 1, value: "lrm", label: "Left · Right · Middle" },
            { tag: "drag-lock-sticky", key: "drag_lock", steps: 2, value: 2, label: "Sticky" },
            { tag: "scroll-edge", key: "scroll_method", steps: 2, value: "edge", label: "Edge" },
            { tag: "transform-normal", key: "transform", steps: 1, value: 0, label: "Normal" },
            { tag: "three-finger-drag", key: "drag_3fg", steps: 1, value: 1, label: "Three fingers" },
            { tag: "four-finger-drag", key: "drag_3fg", steps: 2, value: 2, label: "Four fingers" },
            { tag: "share-always", key: "share_states", steps: 1, value: 1, label: "Always" },
            { tag: "share-except-ime", key: "share_states", steps: 2, value: 2, label: "Except input methods" }
        ];
    }

    function test_enumKeyboardSelectionSavesTheDisplayedMeaning(data) {
        const window = createPage({ kb_layout: "us,de", release_pressed_on_close: true });
        const page = window.page;
        toggleOverride(page, data.key);
        compare(page.draftInputDevices[0].overrides[data.key],
            page.overrideDefinition(data.key).defaultValue);
        const control = focusControl(page, "inputDeviceEnumControl_" + data.key);
        for (let step = 0; step < data.steps; ++step)
            keyClick(Qt.Key_Down);
        compare(control.currentText, data.label);
        compare(page.draftInputDevices[0].overrides[data.key], data.value);
        page.submitDraft();
        const saved = acknowledgeSave(window);
        compare(saved[0].overrides[data.key], data.value);
        compare(saved[0].overrides.kb_layout, "us,de");
        compare(saved[0].overrides.release_pressed_on_close, true);
        const reopened = createPage(saved[0].overrides);
        compare(findChild(reopened.page, "inputDeviceEnumControl_" + data.key).currentText,
            data.label);
        compare(reopened.page.draftDirty, false);
    }

    function test_releaseCleanupStartsOffButPreservesExplicitSavedValues_data() {
        return [
            { tag: "saved-off", value: false },
            { tag: "saved-on", value: true }
        ];
    }

    function test_releaseCleanupStartsOffButPreservesExplicitSavedValues(data) {
        const window = createPage({ release_pressed_on_close: data.value });
        const page = window.page;
        const key = "release_pressed_on_close";
        const control = findChild(page, "inputDeviceBooleanControl_" + key);
        verify(control !== null);
        compare(control.checked, data.value);
        compare(page.draftDirty, false);
        compare(page.overrideDefinition(key).defaultValue, false);

        toggleOverride(page, key);
        verify(!Object.prototype.hasOwnProperty.call(page.draftInputDevices[0].overrides, key));
        verify(!page.deviceExample(page.draftInputDevices[0]).includes(key));
        toggleOverride(page, key);
        compare(page.draftInputDevices[0].overrides[key], false);
        compare(control.checked, false);
        verify(page.deviceExample(page.draftInputDevices[0]).includes(key + " = false"));
        page.synchronizeDraft();
        compare(page.draftInputDevices[0].overrides[key], data.value);
        compare(page.draftDirty, false);
    }

    function test_initialOverrideAndResetDoNotMaterializeInheritedValues() {
        const window = createPage({});
        const page = window.page;
        const key = "release_pressed_on_close";
        compare(Object.keys(page.draftInputDevices[0].overrides).length, 0);
        toggleOverride(page, key);
        compare(page.draftInputDevices[0].overrides[key], false);
        compare(Object.keys(page.draftInputDevices[0].overrides).length, 1);
        page.submitDraft();
        const saved = acknowledgeSave(window);
        compare(saved[0].overrides[key], false);
        compare(Object.keys(saved[0].overrides).length, 1);
        const reopened = createPage(saved[0].overrides);
        compare(findChild(reopened.page, "inputDeviceBooleanControl_" + key).checked, false);

        const reopenedPage = reopened.page;
        reopenedPage.closeEditor();
        focusControl(reopenedPage, "resetInputDevicesDefaultsButton", "inputDevicesScrollView");
        keyClick(Qt.Key_Space);
        compare(reopenedPage.draftInputDevices.length, 0);
        compare(reopenedPage.inputDevices.length, 1);
        compare(reopened.saveSpy.count, 0);
        reopenedPage.submitDraft();
        compare(acknowledgeSave(reopened).length, 0);
    }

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
                serviceAvailable: true
                writable: true
                catalogAvailable: true
                inputDevicesAvailable: true
                revisionToken: "7"
                loadState: "normal"
                managementState: "managed"
                applyState: "current"
                sharedApplySafe: true
                onSaveRequested: inputDevicesPage.busy = true
            }

            SignalSpy {
                id: inputDevicesSaveSpy
                target: inputDevicesPage
                signalName: "saveRequested"
            }
        }
    }
}
