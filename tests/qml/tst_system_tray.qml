pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "SystemTray"
    visible: true
    when: windowShown
    width: 900
    height: 760

    function applications(count) {
        const result = [];
        for (let i = 0; i < count; ++i)
            result.push({ token: "app" + i, id: "application" + i, title: "App " + i,
                toolTip: "<b>plain " + i + "</b>", menuOnly: i === 1, hasMenu: i !== 2,
                status: i === count - 1 ? "NeedsAttention" : "Active" });
        return result;
    }
    QtObject {
        id: client
        property var items: []
        property string last: ""
        property string menuToken: ""
        property bool menuCanGoBack: false
        property string menuError: ""
        property bool menuBusy: false
        property var menuEntries: []
        function activate(token, x, y) { last = "activate " + token; return true; }
        function contextMenu(token, x, y) { last = "context " + token; return true; }
        function openMenu(token) { menuToken = token; last = "menu " + token; return true; }
        function enterSubmenu(id) { menuCanGoBack = true; last = "enter " + id; }
        function back() { menuCanGoBack = false; last = "back"; }
        function closeMenu() { menuToken = ""; }
        function trigger(id) { last = "trigger " + id; return true; }
    }

    function init() {
        client.items = applications(3);
        client.last = "";
        client.menuToken = "";
        client.menuCanGoBack = false;
        client.menuEntries = [
            { id: 1, label: "<i>Pause</i>", enabled: true, toggleType: "checkmark", toggleState: 1 },
            { id: 2, label: "", separator: true, enabled: false },
            { id: 3, label: "Unavailable", enabled: false },
            { id: 4, label: "Actions", enabled: true, hasChildren: true }
        ].map(row => Object.assign({separator: false, hasChildren: false, toggleType: "", toggleState: -1}, row));
    }

    Component {
        id: widget
        SystemTrayWidget {
            id: tray
            client: client
            items: client.items
            width: vertical ? 40 : 96
            height: vertical ? 96 : 40
            keyboardNavigationEnabled: true
            onPanelRequested: button => {
                selectedTrigger = button;
                if (!button.overflow)
                    client.openMenu(button.token);
            }
        }
    }

    function test_inputAndPrivacy() {
        const tray = createTemporaryObject(widget, testCase);
        const first = findChild(tray, "trayButton-app0");
        compare(first.hint, "<b>plain 0</b>");
        compare(first.Accessible.name, "App 0");
        mouseClick(first);
        compare(client.last, "activate app0");
        mouseClick(first, 10, 10, Qt.RightButton);
        compare(client.last, "menu app0");
        mouseClick(findChild(tray, "trayButton-app1"));
        compare(client.last, "menu app1");
        const last = findChild(tray, "trayButton-app2");
        verify(findChild(last, "trayAttention").visible);
        mouseClick(last, 10, 10, Qt.RightButton);
        compare(client.last, "context app2");
        client.items = applications(3).map(row => Object.assign({}, row, {title: "Updated"}));
        compare(first, findChild(tray, "trayButton-app0"));
        compare(first.text, "Updated");
        tray.interactive = false;
        mouseClick(first);
        compare(client.last, "context app2");
        verify(first.Accessible.ignored);
        client.items = [];
        compare(tray.implicitWidth, 0);
    }

    Component {
        id: crowdedBar
        BarWidgetRegion {
            id: area
            width: 126
            height: 40
            widgetModel: ["system-tray", "time", "bell"]
            isTray: i => i === 0
            canShrink: i => i === 1
            widgetDelegate: Item {
                required property int index
                implicitWidth: index === 0 ? 320 : index === 1 ? 90 : 40
                objectName: "slot" + index
                onImplicitWidthChanged: area.scheduleLayout()
            }
        }
    }
    function test_visibleLimitAndReplacementDuringClick() {
        client.items = applications(11);
        const tray = createTemporaryObject(widget, testCase, {width: 400});
        compare(tray.directCount, 10);
        compare(findChild(tray, "trayOverflow").overflowItems.length, 1);
        client.items = applications(10);
        verify(!findChild(tray, "trayOverflow").visible);
        const first = findChild(tray, "trayButton-app0");
        for (const button of [Qt.LeftButton, Qt.RightButton]) {
            mousePress(first, 12, 12, button);
            client.items = Array.from(client.items).reverse();
            mouseRelease(first, 12, 12, button);
            compare(client.last, "");
        }
        tray.width = 32;
        compare(tray.directCount, 0);
        compare(findChild(tray, "trayOverflow").overflowItems.length, 10);
    }

    function test_budgetReservesOverflowAndBell() {
        const area = createTemporaryObject(crowdedBar, testCase);
        const icons = findChild(area, "slot0");
        const bell = findChild(area, "slot2");
        tryCompare(icons, "width", 32);
        compare(bell.x + bell.width, area.width);
        area.width = 370;
        tryCompare(icons, "width", 224);
        compare(findChild(area, "slot1").width, 90);
        compare(bell.x + bell.width, area.width);
    }

    Component {
        id: panel
        TrayPanel {
            y: 120
            width: trigger?.panelWidth || 0
            height: trigger?.panelHeight || 0
            client: client
            property int dismissals: 0
            onDismissRequested: ++dismissals
        }
    }
    function test_overflowAndActions_data() {
        return ["top", "bottom", "left", "right"].map(e => ({ tag: e, edge: e }));
    }
    function test_overflowAndActions(data) {
        client.items = applications(15);
        const tray = createTemporaryObject(widget, testCase, {edge: data.edge});
        compare(tray.directCount, 2);
        compare(tray.preferredLength, 352);
        const more = findChild(tray, "trayOverflow");
        compare(more.overflowItems.length, 13);
        verify(more.attention);
        mouseClick(more);
        compare(tray.selectedTrigger, more);
        const sheet = createTemporaryObject(panel, testCase, {trigger: more});
        const strip = findChild(sheet, "trayOverflowList");
        compare(strip.orientation, tray.vertical ? ListView.Vertical : ListView.Horizontal);
        tryCompare(strip, "count", 13);
        tryVerify(() => !!strip.itemAtIndex(1));
        mouseClick(strip.itemAtIndex(1), 12, 12, Qt.RightButton);
        compare(client.last, "menu app3");
        const menu = findChild(sheet, "trayMenu");
        tryVerify(() => menu.visible && menu.itemAtIndex(3) !== null);
        compare(findChild(sheet, "trayMenuTitle").text, "App 3");
        compare(menu.itemAtIndex(0).Accessible.checked, true);
        mouseClick(menu.itemAtIndex(2));
        compare(client.last, "menu app3");
        mouseClick(menu.itemAtIndex(3));
        compare(client.last, "enter 4");
        mouseClick(findChild(sheet, "trayMenuBack"));
        compare(client.last, "back");
        mouseClick(findChild(sheet, "trayMenuBack"));
        verify(strip.visible);
        mouseClick(strip.itemAtIndex(0));
        compare(client.last, "activate app2");
        compare(sheet.dismissals, 1);
    }

    function test_keyboardNavigation() {
        const tray = createTemporaryObject(widget, testCase);
        const trigger = findChild(tray, "trayButton-app1");
        trigger.forceActiveFocus();
        keyClick(Qt.Key_Return);
        compare(client.last, "menu app1");
        const sheet = createTemporaryObject(panel, testCase, {trigger});
        const menu = findChild(sheet, "trayMenu");
        menu.forceActiveFocus();
        tryCompare(menu, "currentIndex", 0);
        keyClick(Qt.Key_Down);
        compare(menu.currentIndex, 3);
        keyClick(Qt.Key_Right);
        compare(client.last, "enter 4");
        keyClick(Qt.Key_Left);
        compare(client.last, "back");
        keyClick(Qt.Key_Up);
        keyClick(Qt.Key_Return);
        compare(client.last, "trigger 1");
        compare(sheet.dismissals, 1);
        keyClick(Qt.Key_Escape);
        compare(sheet.dismissals, 2);
    }

    Component {
        id: geometry
        EdgePlane {
            id: scene
            required property bool framed
            required property TrayButton button
            width: 800
            height: 680
            property alias popout: popout
            property alias banner: banner
            BarWidgetPopout {
                id: popout
                anchors.fill: parent
                barEdge: scene.edge
                connectedFrame: scene.framed
                anchorX: width - 84
                barEdgeY: 48
                anchorWidth: 32
                attachment: "right"
                reducedMotion: true
                preferredPanelWidth: scene.button?.panelWidth ?? 0
                preferredPanelHeight: scene.button?.panelHeight ?? 0
                bannerProgress: banner.progress
                bannerSide: banner.attachment
                contentComponent: TrayPanel { trigger: scene.button; client: client }
            }
            FrameNotificationBanner {
                id: banner
                anchors.fill: parent
                barEdge: scene.edge
                barHeight: 48
                reducedMotion: true
                summary: "Delivery"
                body: "Message"
                popout: scene.popout
            }
        }
    }

    function test_frameAndStandalone_data() {
        const cases = [];
        for (const edge of ["top", "bottom", "left", "right"]) {
            for (const framed of [true, false])
                cases.push({tag: edge + (framed ? " frame" : " standalone"), edge, framed});
        }
        return cases;
    }
    function test_frameAndStandalone(data) {
        const tray = createTemporaryObject(widget, testCase, {edge: data.edge});
        const trigger = findChild(tray, "trayButton-app1");
        client.openMenu(trigger.token);
        const scene = createTemporaryObject(geometry, testCase, {
            edge: data.edge, framed: data.framed, button: trigger
        });
        const popup = scene.popout;
        popup.requestedOpen = true;
        tryCompare(popup, "progress", 1);
        const sheet = findChild(popup, "trayPanel");
        compare(sheet.width, trigger.panelWidth);
        compare(sheet.height, trigger.panelHeight);
        const origin = sheet.mapToItem(scene, 0, 0);
        const bottom = sheet.mapToItem(scene, 20, 30);
        compare(bottom.x - origin.x, 20);
        compare(bottom.y - origin.y, 30);
        if (data.framed) {
            verify(popup.cornerAttached);
            scene.banner.requestedOpen = true;
            tryCompare(scene.banner, "progress", 1);
            compare(scene.banner.panelRect.top, popup.panelRect.bottom);
            compare(scene.banner.panelRect.right, popup.panelRect.right);
        } else {
            compare(popup.panelRect.top, 56);
        }
        popup.requestedOpen = false;
        tryCompare(popup, "progress", 0);
        verify(!popup.panelItem.visible);
    }
}
