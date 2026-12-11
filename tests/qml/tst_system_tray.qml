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
        config.saved = null;
        config.busy = false;
        config.trayPreferencesSupported = true;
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
                if (!button.overflow && !button.organizing)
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

    QtObject {
        id: config
        property bool available: true
        property bool busy: false
        property bool trayPreferencesSupported: true
        property var saved: null
        function isValidTrayId(id) { return !!id && !id.includes("\n"); }
        function setTrayOrganization(order, hidden, expectedOrder, expectedHidden) {
            saved = {order, hidden, expectedOrder, expectedHidden};
        }
    }

    function test_orderHidingAndRetainedPreferences() {
        client.items = applications(4);
        const tray = createTemporaryObject(widget, testCase, {organizer: config, width: 290,
            preferences: {order: ["application2", "offline", "application0"],
                hidden: ["application3", "offline"], visibleLimit: 2, iconSpacing: 14}});
        compare(tray.cell, 38);
        compare(tray.implicitWidth, 114);
        compare(tray.directItems.map(row => row.token), ["app2", "app0"]);
        compare(tray.overflowItems.map(row => row.token), ["app1", "app3"]);
        verify(tray.edit("app0", "earlier"));
        compare(config.saved.order, ["application0", "offline", "application2", "application1", "application3"]);
        compare(config.saved.hidden, ["application3", "offline"]);
        compare(config.saved.expectedOrder, ["application2", "offline", "application0"]);
        verify(tray.edit("app3", "first"));
        compare(config.saved.order, ["application3", "application2", "offline", "application0"]);
        compare(config.saved.hidden, ["offline"]);
        verify(tray.edit("app0", "hide"));
        compare(config.saved.hidden, ["application3", "offline", "application0"]);
        client.items = client.items.map(row => Object.assign({}, row, {token: row.token + "-new"}));
        compare(tray.directItems.map(row => row.token), ["app2-new", "app0-new"]);
        verify(!tray.edit("app2", "hide"));
        config.busy = true;
        verify(!tray.edit("app2-new", "hide"));
        config.busy = false;
        config.trayPreferencesSupported = false;
        verify(!tray.edit("app2-new", "hide"));
        config.trayPreferencesSupported = true;
    }

    function test_hiddenDuplicatesStayIndividuallyReachable() {
        client.items = [applications(1)[0], {id: "application0", token: "other", title: "App 0"}];
        const tray = createTemporaryObject(widget, testCase, {organizer: config, preferences: {hidden: ["application0"]}});
        compare(tray.directCount, 0);
        compare(tray.implicitWidth, 32);
        const more = findChild(tray, "trayOverflow");
        verify(more.visible && more.attention);
        mouseClick(more);
        const sheet = createTemporaryObject(panel, testCase, {trigger: more});
        const strip = findChild(sheet, "trayOverflowList");
        tryVerify(() => !!strip.itemAtIndex(1));
        compare(strip.count, 2);
        mouseClick(strip.itemAtIndex(1));
        compare(client.last, "activate other");
        mouseClick(strip.itemAtIndex(0), 10, 10, Qt.RightButton, Qt.ShiftModifier);
        tryCompare(more, "organizeToken", "app0");
        const action = findChild(sheet, "trayVisibilityAction");
        compare(action.text, "Show on bar");
        verify(waitForPolish(action.Window.window));
        mouseClick(action);
        compare(config.saved.hidden, []);
        compare(config.saved.expectedHidden, ["application0"]);
    }

    function test_holdRightButtonWithoutKeyboardFocus() {
        const tray = createTemporaryObject(widget, testCase, {organizer: config, keyboardNavigationEnabled: false});
        const first = findChild(tray, "trayButton-app0");
        mousePress(first, 12, 12, Qt.RightButton);
        tryCompare(first, "organizeToken", "app0");
        mouseRelease(first, 12, 12, Qt.RightButton);
        compare(first.organizeToken, "app0");
        compare(tray.selectedTrigger, first);
        compare(client.last, "");
        const sheet = createTemporaryObject(panel, testCase, {trigger: first});
        sheet.forceActiveFocus();
        tryCompare(findChild(sheet, "trayVisibilityAction"), "activeFocus", true);
        keyClick(Qt.Key_Return);
        compare(config.saved.hidden, ["application0"]);
    }

    function test_actionMenuAndKeyboard() {
        const tray = createTemporaryObject(widget, testCase, {organizer: config});
        const first = findChild(tray, "trayButton-app0");
        mouseClick(first, 12, 12, Qt.RightButton);
        compare(client.last, "menu app0");
        const sheet = createTemporaryObject(panel, testCase, {trigger: first});
        const organize = findChild(sheet, "trayOrganize");
        verify(organize.visible);
        mouseClick(organize);
        compare(first.organizeToken, "app0");
        compare(client.menuToken, "");
        const button = findChild(sheet, "trayVisibilityAction");
        verify(button.visible);
        button.forceActiveFocus();
        keyClick(Qt.Key_Return);
        compare(config.saved.hidden, ["application0"]);
        compare(sheet.dismissals, 1);
        const last = findChild(tray, "trayButton-app2");
        last.forceActiveFocus();
        keyClick(Qt.Key_Left, Qt.ControlModifier);
        compare(config.saved.order, ["application0", "application2", "application1"]);
        keyClick(Qt.Key_Menu, Qt.ShiftModifier);
        compare(last.organizeToken, "app2");
        verify(client.last !== "context app2");
    }

    function test_reorderInsideOverflow_data() { return test_overflowAndActions_data(); }
    function test_reorderInsideOverflow(data) {
        client.items = applications(5);
        const tray = createTemporaryObject(widget, testCase, {edge: data.edge, organizer: config});
        const more = findChild(tray, "trayOverflow");
        mouseClick(more);
        const sheet = createTemporaryObject(panel, testCase, {trigger: more});
        const strip = findChild(sheet, "trayOverflowList");
        tryVerify(() => !!strip.itemAtIndex(2));
        const first = strip.itemAtIndex(0);
        mouseDrag(first, 12, 12, tray.vertical ? 0 : 72, tray.vertical ? 72 : 0,
            Qt.LeftButton, Qt.NoModifier, 25);
        verify(!!config.saved);
        compare(config.saved.order, ["application0", "application1", "application3", "application4", "application2"]);
        compare(client.last, "");
        config.saved = null;
        strip.currentIndex = 0;
        strip.forceActiveFocus();
        tryVerify(() => first.activeFocus);
        keyClick(tray.vertical ? Qt.Key_Down : Qt.Key_Right, Qt.ControlModifier);
        verify(!!config.saved);
        compare(config.saved.order, ["application0", "application1", "application3", "application2", "application4"]);
        compare(client.last, "");
    }

    function test_dragOnEveryEdge_data() { return test_overflowAndActions_data(); }
    function test_dragOnEveryEdge(data) {
        const tray = createTemporaryObject(widget, testCase, {edge: data.edge, organizer: config});
        const button = findChild(tray, "trayButton-app0");
        const dx = tray.vertical ? 0 : 64;
        const dy = tray.vertical ? 64 : 0;
        mouseDrag(button, 12, 12, dx, dy, Qt.LeftButton, Qt.NoModifier, 25);
        verify(!!config.saved);
        compare(config.saved.order, ["application1", "application2", "application0"]);
        compare(client.last, "");
        compare(tray.drag, null);
        // Changing item ownership or configuration during a grab cancels it.
        config.saved = null;
        tray.beginDrag("app0", false, 32);
        tray.shiftDrag("app0", 50);
        client.items = applications(2);
        tray.finishDrag("app0", true);
        compare(config.saved, null);
        tray.beginDrag("app0", false, 32);
        tray.shiftDrag("app0", 32);
        // Keep both registration tokens and swap only their claimed IDs.
        client.items = [Object.assign({}, client.items[0], {id: "application1"}),
            Object.assign({}, client.items[1], {id: "application0"})];
        tray.finishDrag("app0", true);
        compare(config.saved, null);
        tray.beginDrag("app0", false, 32);
        tray.shiftDrag("app0", 32);
        tray.preferences = {order: ["application1"]};
        tray.finishDrag("app0", true);
        compare(config.saved, null);
    }

    function test_inlineAndPopupFallback_data() { return test_overflowAndActions_data(); }
    function test_inlineAndPopupFallback(data) {
        client.items = applications(5);
        const tray = createTemporaryObject(widget, testCase, {edge: data.edge, organizer: config,
            preferences: {expansion: "inline", visibleLimit: 1, hidden: ["application1"]}});
        const more = findChild(tray, "trayOverflow");
        compare(tray.directCount, 1);
        mouseClick(more);
        verify(tray.expanded);
        compare(tray.directCount, 5);
        compare(tray.implicitWidth, tray.vertical ? 32 : 192);
        compare(tray.selectedTrigger, null);
        mouseClick(more);
        verify(!tray.expanded);
        if (tray.vertical)
            tray.height = 32;
        else
            tray.width = 32;
        mouseClick(more);
        tryCompare(tray, "expanded", false);
        compare(tray.selectedTrigger, more);
        compare(more.overflowItems.length, 5);
    }

    function test_inlineScrollRevealsExtraIcon_data() { return test_overflowAndActions_data(); }
    function test_inlineScrollRevealsExtraIcon(data) {
        client.items = applications(5);
        const tray = createTemporaryObject(widget, testCase, {edge: data.edge, organizer: config,
            preferences: {expansion: "inline", visibleLimit: 2}});
        const strip = findChild(tray, "trayInlineStrip");
        mouseClick(findChild(tray, "trayOverflow"));
        tryCompare(strip, tray.vertical ? "contentY" : "contentX", 32);
        tray.preferences = {expansion: "popup", visibleLimit: 2};
        verify(!tray.expanded);
        compare(strip.contentX, 0);
        compare(strip.contentY, 0);
    }

    Component {
        id: scaledSample
        Rectangle {
            width: 64
            height: 64
            color: "white"
            TrayArtwork {
                iconResolver: null
                entry: ({iconSource: "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'%3E%3Ccircle cx='12' cy='12' r='8' fill='%237c91ff'/%3E%3C/svg%3E"})
                preferences: ({tint: "monochrome"})
                label: "Test"
            }
        }
    }
    function test_tintFitsScaledScreen() {
        const sample = createTemporaryObject(scaledSample, testCase);
        const size = Math.round(19 * sample.Screen.devicePixelRatio);
        const center = Math.floor(size / 2);
        // The circle has a transparent border on all sides. Reading only
        // the logical part of the canvas cuts off the right and bottom.
        tryVerify(() => {
            const image = grabImage(sample);
            return image.red(center, center) === image.blue(center, center)
                && image.red(center, center) < 250 && image.red(center, center) > 0
                && image.red(center, size - 1) === 255 && image.red(size - 1, center) === 255
                && image.red(center, 0) === 255 && image.red(0, center) === 255;
        });
    }

    function test_recolorKeepsArtworkAndAlpha() {
        client.items = [{token: "pixel", id: "pixel", iconSource:
            "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'%3E%3Ccircle cx='12' cy='12' r='9' fill='%237c91ff'/%3E%3C/svg%3E"}];
        const tray = createTemporaryObject(widget, testCase);
        const icon = findChild(findChild(tray, "trayButton-pixel"), "trayArtwork");
        tryVerify(() => !!icon.artwork);
        tryCompare(icon.artwork, "status", Image.Ready);
        const original = grabImage(icon);
        compare(original.red(9, 9), 124);
        tray.preferences = {tint: "monochrome"};
        tryVerify(() => {
            const mono = grabImage(icon);
            return mono.red(9, 9) === mono.blue(9, 9) && mono.red(9, 9) > 0 && mono.red(9, 9) < 255;
        });
        compare(grabImage(icon).alpha(1, 1), original.alpha(1, 1));
        const gray = grabImage(icon);
        const entry = client.items[0];
        client.items = [Object.assign({}, entry, {iconSource: entry.iconSource.replace("7c91ff", "ffff00")})];
        tryVerify(() => {
            const updated = grabImage(icon);
            return updated.red(9, 9) === updated.blue(9, 9) && updated.red(9, 9) < 255
                && updated.red(9, 9) > gray.red(9, 9);
        });
        client.items = [entry];
        tryVerify(() => grabImage(icon).equals(gray));
        tray.preferences = {tint: "primary", tintStrength: 100};
        tryVerify(() => {
            const color = grabImage(icon);
            return color.red(9, 9) !== color.blue(9, 9) && color.blue(9, 9) !== 255;
        });
        const primary = grabImage(icon);
        tray.preferences = {tint: "secondary", tintStrength: 100};
        tryVerify(() => !grabImage(icon).equals(primary));
        tray.preferences = {tint: "secondary", tintStrength: 0};
        tryVerify(() => grabImage(icon).equals(original));
    }
}
