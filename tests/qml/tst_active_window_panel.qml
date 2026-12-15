pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import QtQuick.Controls
import HyprShelld.UI

TestCase {
    id: testCase

    name: "ActiveWindowPanel"
    when: windowShown
    visible: true
    width: 340
    height: 320

    Component {
        id: panel

        ActiveWindowPanel {
            property var requests: []
            property int dismissals: 0
            appName: "<b>Studio</b>"
            target: ({ floating: false, fullscreenMode: 0, canMaximize: true, canFloat: true, canClose: true })
            destinations: [{id: 3, label: "3"}, {id: "art", label: "<i>Art</i>"}]
            onActionRequested: (action, destination) => requests.push([action, destination])
            onDismissRequested: ++dismissals
        }
    }

    function open() {
        mouseMove(testCase, 315, 298);
        const sheet = createTemporaryObject(panel, testCase);
        verify(!!sheet);
        const menu = findChild(sheet, "activeWindowMenu");
        tryVerify(() => !!menu.itemAtIndex(3));
        return sheet;
    }

    function test_actions_data() {
        return [
            { tag: "maximize", mode: 0, floating: false, action: "maximize" },
            { tag: "restore", mode: 1, floating: false, action: "restore" },
            { tag: "float", mode: 0, floating: false, action: "float" },
            { tag: "tile", mode: 0, floating: true, action: "tile" },
            { tag: "close", mode: 0, floating: false, action: "close" }
        ];
    }

    function test_actions(data) {
        const sheet = open();
        sheet.target = Object.assign({}, sheet.target, {fullscreenMode: data.mode, floating: data.floating});
        const heading = findChild(sheet, "activeWindowHeading");
        compare(heading.text, sheet.appName);
        compare(heading.textFormat, Text.PlainText);
        const action = "activeWindowAction-" + data.action;
        tryVerify(() => !!findChild(sheet, action));
        waitForPolish(findChild(sheet, "activeWindowMenu"));
        const button = findChild(sheet, action);
        verify(button.enabled && button.visible);
        mouseClick(button);
        compare(sheet.requests, [[data.action, null]]);
    }

    function test_workspaceList() {
        const sheet = open();
        mouseClick(findChild(sheet, "activeWindowAction-move"));
        verify(sheet.choosing);
        mouseClick(findChild(sheet, "activeWindowBack"));
        verify(!sheet.choosing);
        compare(sheet.requests.length, 0);
        const list = findChild(sheet, "activeWindowMenu");
        list.forceActiveFocus();
        compare(list.currentIndex, 2);
        keyClick(Qt.Key_Right);
        verify(sheet.choosing);
        tryVerify(() => !!findChild(sheet, "activeWindowWorkspace-art"));
        const art = findChild(sheet, "activeWindowWorkspace-art");
        compare(art.contentItem.textFormat, Text.PlainText);
        compare(art.text, sheet.destinations[1].label);
        mouseClick(art);
        compare(sheet.requests, [["move", sheet.destinations[1]]]);
    }

    function test_pointerAndKeyboardShareOneHighlight() {
        const sheet = open();
        const list = findChild(sheet, "activeWindowMenu");
        list.forceActiveFocus();
        mouseMove(sheet, 132, 130);
        tryCompare(list, "currentIndex", 1);
        verify(list.itemAtIndex(1).highlighted);
        verify(!list.itemAtIndex(0).highlighted && !list.itemAtIndex(0).hovered);
        keyClick(Qt.Key_Down);
        compare(list.currentIndex, 2);
        verify(list.itemAtIndex(2).highlighted);
        verify(!list.itemAtIndex(1).highlighted && !list.itemAtIndex(1).hovered);
        mouseMove(sheet, 132, 78);
        tryCompare(list, "currentIndex", 0);
        keyClick(Qt.Key_Return);
        compare(sheet.requests, [["maximize", null]]);
    }

    function test_scrollPastStationaryPointer() {
        const sheet = open();
        sheet.destinations = [35, 89, 2, 42, 67, 3].map(id => ({id, label: "Workspace " + id}));
        const list = findChild(sheet, "activeWindowMenu");
        list.forceActiveFocus();
        mouseMove(sheet, 132, 182);
        mouseClick(sheet, 132, 182);
        tryVerify(() => sheet.choosing);
        waitForPolish(list);
        waitForRendering(list);
        compare(list.currentIndex, 0);
        // The picker has room for just under five rows. Moving onto the
        // fifth scrolls the content a little even before the final row.
        for (let i = 1; i <= 5; ++i) {
            keyClick(Qt.Key_Down);
            // Let Qt deliver the synthetic pointer update caused by scrolling.
            wait(80);
            compare(list.currentIndex, i);
        }
        verify(list.currentItem.y + list.currentItem.height <= list.contentY + list.height);
        keyClick(Qt.Key_Return);
        compare(sheet.requests[0][1].id, 3);
    }

    function test_workspaceScrollAndKeys() {
        const sheet = open();
        sheet.destinations = Array.from({length: 30}, (_, i) => ({id: i + 2, label: "Workspace " + (i + 2)}));
        const list = findChild(sheet, "activeWindowMenu");
        list.forceActiveFocus();
        list.currentIndex = 2;
        keyClick(Qt.Key_Return);
        verify(sheet.choosing);
        compare(list.currentIndex, 0);
        waitForPolish(list);
        // Scrolling rows under a stationary pointer must not change the keyboard choice.
        mouseMove(sheet, 132, 78);
        keyClick(Qt.Key_Up);
        compare(list.currentIndex, 29);
        tryVerify(() => list.contentY > 0);
        waitForRendering(list);
        compare(list.currentIndex, 29);
        verify(list.currentItem.y + list.currentItem.height <= list.contentY + list.height);
        keyClick(Qt.Key_Enter);
        compare(sheet.requests, [["move", sheet.destinations[29]]]);
        keyClick(Qt.Key_Left);
        verify(!sheet.choosing);
        keyClick(Qt.Key_Escape);
        compare(sheet.dismissals, 1);
    }

    function test_unavailableActions() {
        const sheet = open();
        sheet.target = Object.assign({}, sheet.target, {canMaximize: false, canClose: false});
        sheet.destinations = [];
        const list = findChild(sheet, "activeWindowMenu");
        for (const action of ["maximize", "move", "close"]) {
            const row = findChild(sheet, "activeWindowAction-" + action);
            verify(!row.enabled);
            mouseClick(row);
        }
        compare(sheet.requests.length, 0);
        verify(!sheet.choosing);
        verify(findChild(sheet, "activeWindowAction-maximize").Accessible.description.length > 0);
        list.forceActiveFocus();
        list.currentIndex = 1;
        keyClick(Qt.Key_Down);
        compare(list.currentIndex, 1);
        keyClick(Qt.Key_Space);
        compare(sheet.requests, [["float", null]]);
        const oldAction = sheet.actions[1];
        sheet.target = null;
        sheet.choose(oldAction);
        keyClick(Qt.Key_Return);
        compare(sheet.requests.length, 1);
        mouseClick(findChild(sheet, "activeWindowDismiss"));
        compare(sheet.dismissals, 1);
    }

    function test_maximizeHint() {
        const sheet = open();
        sheet.target = Object.assign({}, sheet.target, {canMaximize: false});
        const list = findChild(sheet, "activeWindowMenu");
        mouseMove(sheet, 132, 78);
        tryVerify(() => list.ToolTip.visible);
        compare(list.ToolTip.text, sheet.maximizeHint);
        mouseMove(sheet, 132, 130);
        tryVerify(() => !list.ToolTip.visible);
    }

    function test_staleChoices() {
        const sheet = open();
        const oldAction = sheet.actions[0];
        sheet.target = Object.assign({}, sheet.target, {fullscreenMode: 1});
        sheet.choose(oldAction);
        sheet.choose(sheet.actions[2]);
        verify(sheet.choosing);
        const oldDestination = sheet.destinations[0];
        sheet.destinations = [{id: "art", label: "Art"}];
        sheet.choose(oldDestination);
        sheet.enabled = false;
        sheet.choose(sheet.destinations[0]);
        sheet.enabled = true;
        verify(!sheet.choosing);
        compare(sheet.requests.length, 0);
    }
}
