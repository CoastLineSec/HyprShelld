pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/bard/KeyboardLayoutProtocol.js" as Protocol

TestCase {
    id: testCase
    name: "KeyboardLayoutWidget"
    when: windowShown

    function main(overrides = {}) {
        return Object.assign({name: "keyboard", main: true, layout: "us,de,us", variant: ",,dvorak",
            active_layout_index: 0, active_keymap: "English (US)", capsLock: false, numLock: true}, overrides);
    }

    function state(overrides = {}) {
        return Protocol.snapshot(JSON.stringify({keyboards: [main({main: false}), main(overrides)]}));
    }

    Component {
        id: fixture
        Window {
            id: window
            width: 360
            height: 450
            visible: true
            property alias button: button
            property alias panel: panel
            property int target: -1
            property int menus: 0
            property bool dismissed: false
            property bool settingsOpened: false
            KeyboardLayoutButton {
                id: button
                keyboard: testCase.state()
                onLayoutRequested: index => { window.target = index; }
                onMenuRequested: window.menus++
            }
            KeyboardLayoutPanel {
                id: panel
                y: 95
                keyboard: button.keyboard
                onLayoutRequested: index => { window.target = index; }
                onDismissRequested: window.dismissed = true
                onSettingsRequested: window.settingsOpened = true
            }
        }
    }

    function test_keyboardProtocol() {
        const device = state();
        compare(device.code, "US");
        compare(device.name, "English (US)");
        compare(device.layouts.map(item => item.label), ["US", "DE", "US · dvorak"]);
        verify(!device.capsLock && device.numLock);
        compare(Protocol.switchRequest(device, device, 2), "/switchxkblayout main 2");
        for (const index of [0, -1, "1", 1.1, null, 3, "1\nnext"])
            compare(Protocol.switchRequest(device, device, index), "");
        for (const change of [{name: "replacement"}, {active_layout_index: 1}, {layout: "us,fr,us"}, {variant: ",,intl"}])
            compare(Protocol.switchRequest(device, state(change), 1), "");
        const unusual = state({name: "x; all next", capsLock: "false", numLock: 1});
        compare(Protocol.switchRequest(unusual, unusual, 1), "/switchxkblayout main 1");
        compare(unusual.capsLock, null);
        compare(unusual.numLock, null);
        const legacy = '{"keyboards":[{"main":false,"active_layout_index":none},' + JSON.stringify(main()) + ']}';
        verify(Protocol.completeResponse("j/devices", legacy));
        verify(!Protocol.completeResponse("j/devices", legacy.slice(0, -2)));
        verify(Protocol.completeResponse("/switchxkblayout main 1", "ok"));
        verify(!Protocol.completeResponse("/switchxkblayout main 1", "no device"));
        compare(Protocol.snapshot(legacy).code, "US");
        for (const rows of [[], [main({main: false})], [main(), main()]])
            compare(Protocol.snapshot(JSON.stringify({keyboards: rows})), null);
        for (const overrides of [{layout: ""}, {layout: "us,,de"}, {active_layout_index: null},
                {active_layout_index: -1}, {active_layout_index: 3}, {active_layout_index: "1"}]) {
            const unknown = state(overrides);
            compare(unknown.layouts.length, 0);
            compare(unknown.index, -1);
            compare(unknown.name, "English (US)");
            compare(Protocol.switchRequest(unknown, unknown, 1), "");
        }
    }

    function test_display_data() {
        return ["top", "bottom", "left", "right"].map(edge => ({tag: edge, edge}));
    }

    function test_display(data) {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        button.edge = data.edge;
        const side = ["left", "right"].includes(data.edge);
        const label = findChild(button, "keyboardLayoutLabel");
        const icon = findChild(button, "keyboardLayoutIcon");
        const caps = findChild(button, "keyboardCapsLock");
        const num = findChild(button, "keyboardNumLock");
        compare(label.text, "US·1");
        verify(!caps.visible && !num.visible);
        for (const display of ["icon", "code", "name", "icon-code"]) {
            button.displaySettings = {display, showCapsLock: true, showNumLock: true};
            compare(icon.visible, ["icon", "icon-code"].includes(display));
            compare(label.visible, display !== "icon");
            compare(label.text, display === "name" && !side ? "English (US)" : "US·1");
            compare(label.rotation, 0);
            verify(!caps.visible && num.visible);
        }
        button.keyboard = state({capsLock: true, numLock: false});
        verify(caps.visible && !num.visible);
        button.keyboard = state({capsLock: true});
        verify(caps.visible && num.visible);
        waitForRendering(win.contentItem);
        for (const item of [caps, num, label, icon]) {
            const start = item.mapToItem(button, 0, 0);
            const end = item.mapToItem(button, item.width, item.height);
            verify(start.x >= -0.5 && end.x <= button.width + 0.5);
            verify(start.y >= -0.5 && end.y <= button.height + 0.5);
        }
        button.keyboard = null;
        compare(label.text, "—");
        verify(!caps.visible && !num.visible);
    }

    Component {
        id: shortRail
        Window {
            visible: true
            width: 140
            height: 120
            property alias region: region
            BarWidgetRegion {
                id: region
                width: 57
                height: 44
                verticalBar: true
                widgetModel: [{factory: "keyboard-layout", settings: {
                    display: "icon-code", showCapsLock: true, showNumLock: true
                }}]
                canShrink: i => region.canShrinkWidget(region.widgetModel[i])
                widgetDelegate: BarWidgetSlot {
                    id: slot
                    required property var modelData
                    height: region.height
                    uprightOnSide: true
                    sourceComponent: KeyboardLayoutButton {
                        edge: "left"
                        keyboard: testCase.state({capsLock: true})
                        displaySettings: slot.modelData.settings
                    }
                }
            }
        }
    }

    function test_shortRailKeepsBothBadges() {
        const win = createTemporaryObject(shortRail, null);
        const button = findChild(win.region, "keyboardLayoutButton");
        tryCompare(button, "height", 57);
        for (const name of ["keyboardLayoutIcon", "keyboardLayoutLabel", "keyboardCapsLock", "keyboardNumLock"]) {
            const item = findChild(button, name);
            verify(item.visible);
            const top = item.mapToItem(button, 0, 0);
            const bottom = item.mapToItem(button, item.width, item.height);
            verify(top.y >= -0.5 && bottom.y <= button.height + 0.5, name);
        }
        win.region.width = 150;
        tryVerify(() => button.height === button.implicitHeight && button.height > 57);
    }

    function test_actions() {
        const win = createTemporaryObject(fixture, null);
        win.requestActivate();
        tryCompare(win, "active", true);
        const button = win.button;
        const panel = win.panel;
        mouseClick(button);
        compare(win.target, 1);
        button.keyboard = state({active_layout_index: 2, active_keymap: "English (Dvorak)"});
        compare(button.code, "US·3");
        mouseClick(button);
        compare(win.target, 0);
        mouseClick(button, 12, 12, Qt.RightButton);
        compare(win.menus, 1);
        compare(win.target, 0);
        button.forceActiveFocus();
        keyClick(Qt.Key_Menu);
        compare(win.menus, 2);
        const row = i => findChild(panel, "keyboardLayoutChoice-" + i);
        verify(row(2).Accessible.checked && !row(0).Accessible.checked);
        row(0).forceActiveFocus();
        keyClick(Qt.Key_Down);
        tryCompare(row(1), "activeFocus", true);
        keyClick(Qt.Key_Return);
        compare(win.target, 1);
        panel.switching = true;
        mouseClick(row(0));
        compare(win.target, 1);
        panel.switching = false;
        mouseClick(row(2));
        verify(win.dismissed);
        mouseClick(findChild(panel, "keyboardInputSettings"));
        verify(win.settingsOpened);
        button.keyboard = state({layout: "us"});
        mouseClick(button);
        compare(win.menus, 3);
        button.keyboard = null;
        mouseClick(button);
        compare(win.menus, 4);
        compare(win.target, 1);
        verify(findChild(panel, "keyboardLayoutMessage").visible);
        verify(!findChild(panel, "keyboardLockStatus").visible);
    }
}
