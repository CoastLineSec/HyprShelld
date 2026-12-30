import QtQuick
import QtTest
import "../../src/bard" as Bard
import HyprShelld.UI

TestCase {
    id: testCase

    name: "NotificationCenter"
    when: windowShown
    visible: true
    width: 720
    height: 520

    Component {
        id: fixtureCard
        NotificationCard {
            width: 350
            reducedMotion: true
        }
    }

    Component {
        id: layoutFixture
        Bard.NotificationPlacement {
            area: Qt.rect(12, 74, 1896, 994)
            cardSize: Qt.size(364, 152)
            notification: ({id: 1, side: "right"})
            enabled: true
            outputAvailable: true
        }
    }

    function test_cornerGatesWithoutABar() {
        const place = createTemporaryObject(layoutFixture, testCase);
        verify(place);
        compare(place.cornerNotice.id, 1);
        for (const key of ["fullscreen", "centerOpen", "framed"]) {
            place[key] = true;
            compare(place.cornerNotice, null);
            place[key] = false;
        }
        place.outputAvailable = false;
        compare(place.cornerNotice, null);
        place.outputAvailable = true;
        place.enabled = false;
        compare(place.cornerNotice, null);
    }

    function test_workAreaRefreshesOnArrivalAndPanelOpen() {
        const place = createTemporaryObject(layoutFixture, testCase, {notification: null});
        let requests = 0;
        place.workAreaRequested.connect(() => ++requests);
        const open = Qt.rect(1510, 62, 410, 490);
        const closed = Qt.rect(0, 0, 0, 0);
        place.panel = open;
        compare(requests, 0);
        place.notification = {id: 1, side: "right"};
        compare(requests, 1);
        compare(place.position.x, 1134);
        place.notification = {id: 1, side: "right", version: "replacement"};
        place.panel = Qt.rect(1490, 62, 430, 490);
        compare(requests, 1);
        place.panel = closed;
        compare(place.position.x, 1114);
        place.panel = open;
        compare(requests, 2);
        place.notification = {id: 2, side: "right"};
        compare(requests, 3);
        place.panel = closed;
        place.notification = null;
        place.notification = {id: 2, side: "right"};
        compare(requests, 4);
        place.framed = true;
        place.notification = {id: 3, side: "right"};
        place.panel = open;
        compare(requests, 4);
    }

    function test_closingPanelReleasesItsDockOffset() {
        const place = createTemporaryObject(layoutFixture, testCase);
        place.area = Qt.rect(12, 74, 1808, 994);
        place.panel = Qt.rect(1418, 62, 406, 568);
        compare(place.position, Qt.point(1042, 74));
        place.panelRequested = false;
        place.panel = Qt.rect(1514, 62, 406, 568);
        compare(place.position, Qt.point(1042, 74));
        place.panel = Qt.rect(0, 0, 0, 0);
        compare(place.position, Qt.point(1042, 74));
    }

    function test_openPanelAndCard_data() {
        return [
            {tag: "right", side: "right", panel: Qt.rect(1510, 62, 410, 490), x: 1134},
            {tag: "left", side: "left", panel: Qt.rect(0, 62, 410, 490), x: 422},
            {tag: "bottom", side: "right", panel: Qt.rect(1510, 620, 410, 440), x: 1544},
            {tag: "unrelated", side: "right", panel: Qt.rect(12, 62, 390, 440), x: 1544},
            {tag: "opposite", side: "right", panel: Qt.rect(380, 62, 1540, 490), x: 12}
        ];
    }

    function test_openPanelAndCard(row) {
        const place = createTemporaryObject(layoutFixture, testCase, {notification: {id: 2, side: row.side}});
        const normal = place.position.x;
        place.panel = row.panel;
        compare(place.position.x, row.x);
        compare(place.position.y, 74);
        verify(!place.blockBody);
        place.panel = Qt.rect(0, 0, 0, 0);
        compare(place.position.x, row.x);
        place.notification = {id: 3, side: row.side};
        compare(place.position.x, normal);
        place.notification = null;
        place.panel = row.panel;
        place.notification = {id: 4, side: row.side};
        compare(place.position.x, row.x);
    }

    function test_closingCardHoldsOnlyItsGeometry_data() {
        return [
            {tag: "left", side: "left", x: 12, y: 74},
            {tag: "panel", side: "right", panel: true, x: 1134, y: 74},
            {tag: "both-close", side: "right", panel: true, closePanel: true, x: 1134, y: 74},
            {tag: "prompt", side: "right", prompt: true, x: 1544, y: 258}
        ];
    }

    function test_closingCardHoldsOnlyItsGeometry(row) {
        const place = createTemporaryObject(layoutFixture, testCase);
        place.cardVisible = true;
        place.notification = {id: 5, side: row.side};
        if (row.panel)
            place.panel = Qt.rect(1510, 62, 410, 490);
        if (row.prompt)
            place.firewall = Qt.rect(1498, 74, 410, 172);
        compare(place.position, Qt.point(row.x, row.y));
        place.notification = null;
        if (row.closePanel)
            place.panel = Qt.rect(0, 0, 0, 0);
        place.firewall = Qt.rect(0, 0, 0, 0);
        compare(place.position, Qt.point(row.x, row.y));
        compare(place.left, row.side === "left");
        verify(!place.shieldPanel);
        compare(place.cornerNotice, null);
        place.panel = Qt.rect(0, 0, 0, 0);
        place.cardVisible = false;
        compare(place.position, Qt.point(1544, 74));
        verify(!place.left);
    }

    function test_newNoticeDuringClose() {
        const place = createTemporaryObject(layoutFixture, testCase);
        place.cardVisible = true;
        for (const id of [1, 2]) {
            place.panel = Qt.rect(1510, 62, 410, 490);
            compare(place.position.x, 1134);
            place.panel = Qt.rect(0, 0, 0, 0);
            place.notification = null;
            compare(place.position.x, 1134);
            place.notification = {id, side: "right"};
            compare(place.position.x, 1544);
        }
    }

    function test_blockOnlyWhenNoFreeSpace() {
        const place = createTemporaryObject(layoutFixture, testCase);
        place.area = Qt.rect(12, 74, 480, 710);
        place.panel = Qt.rect(80, 62, 410, 440);
        compare(place.position.y, 514);
        verify(!place.blockBody);
        place.panel = Qt.rect(80, 62, 410, 690);
        verify(place.blockBody);
        verify(place.shieldPanel);
        place.centerOpen = true;
        verify(!place.shieldPanel);
        place.centerOpen = false;
        place.notification = null;
        verify(!place.shieldPanel);
        place.notification = {id: 3, side: "right"};
        verify(place.shieldPanel);
        place.panel = Qt.rect(0, 0, 0, 0);
        verify(!place.blockBody);
        verify(place.shieldPanel); // Before the next popout reports its geometry.
        place.panel = Qt.rect(80, 450, 410, 100);
        verify(!place.shieldPanel);
    }

    function test_promptOnlyDisplacesAnIntersectingCard() {
        const place = createTemporaryObject(layoutFixture, testCase);
        place.firewall = Qt.rect(1498, 74, 410, 172);
        compare(place.position, Qt.point(1544, 258));
        place.notification = {id: 2, side: "left"};
        compare(place.position, Qt.point(12, 74));
        place.area = Qt.rect(12, 74, 690, 994);
        place.firewall = Qt.rect(292, 74, 410, 172);
        compare(place.position, Qt.point(12, 258));
        place.firewall = Qt.rect(0, 0, 0, 0);
        compare(place.position, Qt.point(12, 74));
    }

    function test_shortReplacementKeepsTransparentBufferOutOfLayout() {
        const place = createTemporaryObject(layoutFixture, testCase);
        const tall = place.surfaceHeight;
        verify(tall >= place.cardSize.height);
        place.cardSize = Qt.size(364, 96);
        compare(place.surfaceHeight, tall);
        place.panel = Qt.rect(1510, 176, 410, 490);
        compare(place.position, Qt.point(1544, 74));
        verify(!place.blockBody);
        place.cardSize = Qt.size(364, 232);
        compare(place.position, Qt.point(1134, 74));
        verify(place.surfaceHeight >= 232);
        place.cardSize = Qt.size(364, 96);
        verify(place.surfaceHeight >= 232);
    }

    function test_reservedArtwork() {
        for (const name of ["Files", "Emaild"]) {
            verify(ShellTheme.notificationIcon(name).length > 0);
            compare(ShellTheme.notificationIcon(name + " (app)"), "");
        }
    }

    function test_cornerDelivery() {
        const card = createTemporaryObject(fixtureCard, testCase);
        verify(card);
        const bell = {componentId: "io.github.coastlinesec.hyprshelld.notifications"};
        compare(card.corner("top", [bell], [], []), "left");
        compare(card.corner("bottom", [], [], [bell]), "right");
        compare(card.corner("top", [], [bell], []), "right");
        compare(card.corner("left", [], [], [bell]), "left");
        compare(card.corner("right", [bell], [], []), "right");
        compare(card.corner("left", [], [], []), "right");
        let closed = [], invoked = [];
        card.dismissRequested.connect(token => closed.push(token));
        card.actionRequested.connect((token, index) => invoked.push([token, index]));
        const plain = {version: "one", appName: "Files", summary: "<b>Done</b>", body: "Word ".repeat(180), actions: []};
        card.notice = plain;
        compare(card.progress, 1);
        compare(findChild(card, "cardSummary").textFormat, Text.PlainText);
        const text = findChild(card, "cardBody");
        compare(text.maximumLineCount, 2);
        tryVerify(() => text.truncated);
        const close = card.dismissButton;
        verify(close.visible);
        compare(close.focusPolicy, Qt.NoFocus);
        mousePress(close);
        card.notice = Object.assign({}, plain, {version: "two", token: "two", actions: ["Open", "Ignore"]});
        mouseRelease(close);
        compare(closed.length, 0);
        mouseClick(close);
        compare(closed, ["two"]);
        const first = findChild(card, "notificationAction-0");
        const second = findChild(card, "notificationAction-1");
        tryVerify(() => second.x > first.x);
        for (const [i, button] of [first, second].entries()) {
            const origin = button.mapToItem(card, 0, 0);
            compare(card.actionRect(i), Qt.rect(origin.x, origin.y, button.width, button.height));
        }
        compare(card.actionRect(2).width, 0);
        verify(first.visible);
        compare(first.focusPolicy, Qt.NoFocus);
        mouseClick(first);
        compare(invoked, [["two", 0]]);
        mousePress(first);
        card.notice = Object.assign({}, card.notice, {version: "three", token: "three", critical: true});
        mouseRelease(first);
        compare(invoked.length, 1);
        card.notice = null;
        compare(card.progress, 0);
        verify(!card.visible);
    }

    function test_versionedPlainFrameDismiss() {
        const banner = createTemporaryObject(fixtureBanner, testCase, {dismissToken: "first"});
        verify(banner);
        const close = findChild(banner, "dismissBanner");
        verify(close.visible);
        compare(banner.actionRect.width, close.width);
        let closed = [];
        banner.dismissRequested.connect(token => closed.push(token));
        mousePress(close);
        banner.dismissToken = "second";
        mouseRelease(close);
        compare(closed, []);
        mouseClick(close);
        compare(closed, ["second"]);
    }

    Component { id: fixtureModel; ListModel {} }
    Component { id: fixtureCenter; NotificationCenter { width: 352; height: 220 } }
    Component { id: fixtureButton; NotificationButton {} }
    Component {
        id: fixturePopout
        BarWidgetPopout {
            width: 720
            height: 520
            preferredPanelWidth: FrameGeometry.notificationCenterWidth
            preferredPanelHeight: FrameGeometry.notificationCenterHeight
            reducedMotion: true
            requestedOpen: true
            attachment: "right"
            barEdgeY: 44
            anchorX: 680
            contentComponent: NotificationCenter { entries: null; available: true }
        }
    }
    Component {
        id: fixtureBanner
        FrameNotificationBanner {
            width: 720
            height: 520
            barHeight: 44
            reducedMotion: true
            requestedOpen: true
        }
    }

    function record(key) {
        return {entryKey: key, entryAppName: "Test app", entrySummary: "Notice " + key,
            entryBody: "Text belonging to " + key};
    }

    function test_lockPrivacyLinkUsesKeyboardWithoutMutatingNotifications() {
        const entries = createTemporaryObject(fixtureModel, testCase);
        const center = createTemporaryObject(fixtureCenter, testCase, {entries, available: false});
        const privacy = findChild(center, "notificationCenterPrivacy");
        const close = findChild(center, "closeNotificationCenter");
        let opens = 0;
        center.lockPrivacyRequested.connect(() => ++opens);
        close.forceActiveFocus();
        keyClick(Qt.Key_Tab);
        tryVerify(() => privacy.activeFocus);
        compare(privacy.Accessible.name, "Lock screen privacy");
        keyClick(Qt.Key_Return);
        compare(opens, 1);
        keyClick(Qt.Key_Tab);
        tryVerify(() => close.activeFocus);
        center.available = true;
        entries.append(record("kept"));
        const list = findChild(center, "activeNotificationList");
        tryVerify(() => list.visible);
        list.forceActiveFocus();
        keyClick(Qt.Key_Tab);
        tryVerify(() => privacy.activeFocus);
        mouseClick(privacy);
        compare(opens, 2);
        compare(entries.count, 1);
    }

    function test_unavailableEmptyAndPlainText() {
        const entries = createTemporaryObject(fixtureModel, testCase);
        const center = createTemporaryObject(fixtureCenter, testCase, {entries, available: false});
        verify(center !== null);
        const list = findChild(center, "activeNotificationList");
        const state = findChild(center, "notificationCenterState");
        compare(state.text, "Notifications unavailable");
        verify(state.visible && !list.visible);
        center.available = true;
        compare(state.text, "No active notifications");
        const entry = record("plain");
        entry.entryBody = "<b>literal</b> <img src='test.png'>";
        entries.append(entry);
        tryVerify(() => list.visible && list.currentItem !== null);
        compare(list.currentItem.Accessible.name, "Test app. Notice plain. " + entry.entryBody);
        for (const field of ["entryAppName", "entrySummary", "entryBody"])
            compare(findChild(list.currentItem, field).textFormat, Text.PlainText);
        compare(findChild(list.currentItem, "entryBody").text, entry.entryBody);
        entries.setProperty(0, "entrySummary", "Edited title");
        tryVerify(() => list.currentItem.Accessible.name.includes("Edited title"));
        center.available = false;
        verify(!list.visible && state.visible);
    }

    function test_narrowPopulatedCenterKeepsScrollbarGutter() {
        const entries = createTemporaryObject(fixtureModel, testCase);
        entries.append({entryKey: "mail", entryAppName: "Calendar",
            entrySummary: "Mailbox", entryBody: "Meeting today"});
        const center = createTemporaryObject(fixtureCenter, testCase, {entries, available: true});
        const list = findChild(center, "activeNotificationList");
        tryVerify(() => !!list.currentItem && list.contentHeight <= list.height);
        const row = list.currentItem;
        const fullWidth = row.width;
        center.height = 85;
        tryVerify(() => list.contentHeight > list.height);
        compare(row.width, fullWidth);
        center.height = 360;
        for (const width of [110, 95, 85, 80, 72, 64, 40, 24]) {
            center.width = width;
            verify(row.width >= 0);
            verify(findChild(row, "entryBody").width >= 0);
            compare(row.Accessible.name, "Calendar. Mailbox. Meeting today");
        }
        center.width = 352;
        compare(row.width, fullWidth);
    }

    function test_keyboardAndMouseDismissPreserveFocus() {
        const entries = createTemporaryObject(fixtureModel, testCase);
        for (const key of ["first", "next", "last"])
            entries.append(record(key));
        const center = createTemporaryObject(fixtureCenter, testCase, {entries, available: true});
        verify(center !== null);
        const list = findChild(center, "activeNotificationList");
        const close = findChild(center, "closeNotificationCenter");
        const dismissed = [];
        let closed = 0;
        center.dismissRequested.connect(key => {
            dismissed.push(key);
            for (let i = 0; i < entries.count; i++) {
                if (entries.get(i).entryKey === key) {
                    entries.remove(i);
                    break;
                }
            }
        });
        center.closeRequested.connect(() => ++closed);
        close.forceActiveFocus();
        keyClick(Qt.Key_Tab);
        tryVerify(() => list.activeFocus);
        keyClick(Qt.Key_Down);
        compare(list.currentIndex, 1);
        keyClick(Qt.Key_Delete);
        compare(dismissed.join(), "next");
        tryVerify(() => list.activeFocus && list.currentItem?.entryKey === "last");

        const button = findChild(list.contentItem, "dismissNotification-first");
        verify(button !== null);
        mouseClick(button);
        compare(dismissed.join(), "next,first");
        tryVerify(() => list.activeFocus && list.currentItem.entryKey === "last");
        keyClick(Qt.Key_Delete);
        compare(dismissed.join(), "next,first,last");
        tryVerify(() => close.activeFocus);
        keyClick(Qt.Key_Escape);
        compare(closed, 1);
        keyClick(Qt.Key_Space);
        compare(closed, 2);
    }

    function test_historyIsOptInAndClearsOnlyExpiredRows() {
        const entries = createTemporaryObject(fixtureModel, testCase);
        const history = createTemporaryObject(fixtureModel, testCase);
        entries.append(record("still-active"));
        const center = createTemporaryObject(fixtureCenter, testCase, {entries, available: true,
            historyEntries: history});
        const switchPage = findChild(center, "notificationHistoryButton");
        const clear = findChild(center, "clearNotificationHistory");
        const state = findChild(center, "notificationCenterState");
        verify(!switchPage.visible && !clear.visible);

        center.historyEnabled = true;
        verify(switchPage.visible && !clear.visible);
        const close = findChild(center, "closeNotificationCenter");
        close.forceActiveFocus();
        keyClick(Qt.Key_Tab);
        tryVerify(() => switchPage.activeFocus);
        keyClick(Qt.Key_Return);
        compare(switchPage.text, "Active");
        verify(clear.visible && !clear.enabled);
        compare(state.text, "No notification history");

        const expired = record("expired");
        expired.entryBody = "<b>expired</b>";
        history.append(expired);
        const list = findChild(center, "notificationHistoryList");
        tryVerify(() => clear.enabled && list.currentItem !== null && list.visible);
        compare(findChild(list.currentItem, "entryBody").text, expired.entryBody);
        compare(findChild(list.currentItem, "entryBody").textFormat, Text.PlainText);
        verify(!findChild(list.currentItem, "dismissNotification-expired").visible);

        let clears = 0;
        let dismissals = 0;
        center.dismissRequested.connect(() => ++dismissals);
        center.clearHistoryRequested.connect(() => { ++clears; history.clear(); });
        keyClick(Qt.Key_Tab);
        tryVerify(() => clear.activeFocus);
        keyClick(Qt.Key_Tab);
        tryVerify(() => list.activeFocus);
        keyClick(Qt.Key_Delete);
        compare(dismissals, 0);
        compare(history.count, 1);
        keyClick(Qt.Key_Backtab);
        tryVerify(() => clear.activeFocus);
        keyClick(Qt.Key_Space);
        tryVerify(() => state.visible && !clear.enabled && switchPage.activeFocus);
        compare(state.text, "No notification history");
        compare(clears, 1);
        compare(entries.count, 1);

        mouseClick(switchPage);
        compare(switchPage.text, "History");
        verify(!clear.visible);
        const active = findChild(center, "activeNotificationList");
        tryVerify(() => active.currentItem?.entryKey === "still-active");
        verify(findChild(active.currentItem, "dismissNotification-still-active").visible);
    }

    function test_historyViewWithdrawsWithPolicyOrProvider_data() {
        return [{tag: "setting disabled", disable: true}, {tag: "provider lost", disable: false}];
    }

    function test_historyViewWithdrawsWithPolicyOrProvider(data) {
        const entries = createTemporaryObject(fixtureModel, testCase);
        const history = createTemporaryObject(fixtureModel, testCase);
        entries.append(record("current"));
        history.append(record("old"));
        const center = createTemporaryObject(fixtureCenter, testCase, {entries, available: true,
            historyEnabled: true, historyEntries: history});
        const switchPage = findChild(center, "notificationHistoryButton");
        const close = findChild(center, "closeNotificationCenter");
        mouseClick(switchPage);
        const list = findChild(center, "notificationHistoryList");
        tryVerify(() => list.currentItem?.entryKey === "old");
        list.forceActiveFocus();
        if (data.disable)
            center.historyEnabled = false;
        else
            center.available = false;
        tryVerify(() => !switchPage.visible && !center.showingHistory && close.activeFocus);
        verify(!findChild(center, "clearNotificationHistory").visible);
        compare(list.visible, data.disable);
        center.available = true;
        center.historyEnabled = true;
        tryVerify(() => list.currentItem?.entryKey === "current" && list.visible && switchPage.visible);
        verify(!center.showingHistory);
    }

    function test_keyboardCanReachAndReadOverflow() {
        const entries = createTemporaryObject(fixtureModel, testCase);
        for (let i = 0; i < 24; i++)
            entries.append(record("item-" + i));
        const center = createTemporaryObject(fixtureCenter, testCase, {entries, available: true});
        const list = findChild(center, "activeNotificationList");
        list.forceActiveFocus();
        for (let i = 1; i < 24; i++)
            keyClick(Qt.Key_Down);
        tryCompare(list, "currentIndex", 23);
        tryVerify(() => list.contentY > 0 && list.currentItem.entryKey === "item-23");
        const note = record("long");
        note.entryBody = "A readable long message. ".repeat(128);
        entries.set(23, note);
        tryVerify(() => list.currentItem.height > list.height);
        list.positionViewAtIndex(23, ListView.Beginning);
        const before = list.contentY;
        keyClick(Qt.Key_PageDown);
        verify(list.contentY > before);
        keyClick(Qt.Key_PageUp);
        compare(list.contentY, before);
    }

    function test_bannerQuickActions_data() {
        return [
            {tag: "top", edge: "top", area: 720},
            {tag: "bottom", edge: "bottom", area: 720},
            {tag: "left", edge: "left", area: 720},
            {tag: "right", edge: "right", area: 720},
            {tag: "narrow", edge: "top", area: 291},
            {tag: "too narrow", edge: "bottom", area: 186}
        ];
    }

    function test_bannerQuickActions(data) {
        const banner = createTemporaryObject(fixtureBanner, testCase, {
            barEdge: data.edge, width: data.area, summary: "New messages", body: "Preview",
            actionToken: "first", actionLabels: ["Open", "Mark all read", "Archive all"]
        });
        let invoked = [];
        let dismissed = [];
        banner.actionRequested.connect((token, index) => invoked.push([token, index]));
        banner.dismissRequested.connect(token => dismissed.push(token));
        const open = findChild(banner, "notificationAction-0");
        const read = findChild(banner, "notificationAction-1");
        const archive = findChild(banner, "notificationAction-2");
        const dismiss = findChild(banner, "dismissBanner");
        if (data.area < 210) {
            compare(banner.actionRect.width, 0);
            verify(!dismiss.visible && !read.visible);
            return;
        }
        tryVerify(() => open.visible && archive.visible && dismiss.visible);
        compare(read.Accessible.name, "Mark all read");
        compare(read.contentItem.textFormat, Text.PlainText);
        tryVerify(() => open.width > 0 && read.x >= open.x + open.width && dismiss.x >= archive.x + archive.width);
        verify(banner.actionRect.width >= dismiss.x + dismiss.width);
        verify(banner.actionRect.height >= read.height);
        mousePress(open);
        banner.actionToken = "replacement";
        mouseRelease(open);
        compare(invoked.length, 0);
        mouseClick(read);
        compare(invoked, [["replacement", 1]]);
        mouseClick(dismiss);
        compare(dismissed, ["replacement"]);
        banner.requestedOpen = false;
        compare(banner.actionRect.width, 0);
        verify(!read.enabled);
    }

    function test_centerQuickActionsFocusAndHistory() {
        const entry = record("mail");
        entry.entryActionToken = "current";
        entry.entryActionLabels = ["Open", "Mark read", "Archive"];
        const entries = [entry];
        const center = createTemporaryObject(fixtureCenter, testCase, {entries, available: true,
            historyEnabled: true, historyEntries: entries, width: 274});
        let invoked = [];
        center.actionRequested.connect((token, index) => invoked.push([token, index]));
        const list = findChild(center, "activeNotificationList");
        tryVerify(() => !!list.currentItem?.firstAction);
        const read = findChild(list.currentItem, "notificationAction-1");
        const archive = findChild(list.currentItem, "notificationAction-2");
        list.forceActiveFocus();
        keyClick(Qt.Key_Tab);
        tryVerify(() => list.currentItem.firstAction.activeFocus);
        keyClick(Qt.Key_Tab);
        tryVerify(() => read.activeFocus);
        keyClick(Qt.Key_Return);
        compare(invoked, [["current", 1]]);
        mouseClick(archive);
        compare(invoked, [["current", 1], ["current", 2]]);
        mouseClick(findChild(center, "notificationHistoryButton"));
        tryVerify(() => center.showingHistory && list.currentItem !== null && !list.currentItem.firstAction);
    }

    function test_disabledBellRedactsCount() {
        const trigger = createTemporaryObject(fixtureButton, testCase, {notificationCount: 3});
        const badge = findChild(trigger, "notificationUnreadDot");
        verify(badge.visible);
        verify(trigger.Accessible.description.includes("3"));
        trigger.enabled = false;
        verify(!badge.visible);
        verify(trigger.Accessible.ignored);
        compare(trigger.Accessible.description, "");
    }

    function test_buttonAndCenterPlacement_data() {
        return [{tag: "bar", connected: false}, {tag: "frame", connected: true}];
    }

    function test_buttonAndCenterPlacement(data) {
        const trigger = createTemporaryObject(fixtureButton, testCase);
        let triggered = 0;
        trigger.clicked.connect(() => ++triggered);
        mouseClick(trigger);
        trigger.forceActiveFocus();
        keyClick(Qt.Key_Space);
        keyClick(Qt.Key_Return);
        compare(triggered, 3);
        trigger.selected = true;
        verify(trigger.Accessible.checked);

        const popout = createTemporaryObject(fixturePopout, testCase, {connectedFrame: data.connected});
        verify(popout !== null);
        compare(popout.panelRect.width, FrameGeometry.notificationCenterWidth);
        compare(popout.panelRect.height, FrameGeometry.notificationCenterHeight);
        if (data.connected) {
            const banner = createTemporaryObject(fixtureBanner, testCase, {popout: popout});
            popout.bannerProgress = Qt.binding(() => banner.progress);
            compare(banner.panelRect.top, popout.panelRect.bottom);
            compare(banner.panelRect.width, popout.panelRect.width);
            compare(banner.panelRect.right, popout.width - popout.railThickness);
            popout.height = 290;
            banner.height = 290;
            verify(popout.panelRect.height < FrameGeometry.notificationCenterHeight);
            compare(banner.panelRect.top, popout.panelRect.bottom);
            verify(banner.panelRect.height > 0);
            verify(banner.panelRect.bottom <= popout.height - popout.railThickness);
        } else {
            verify(popout.panelRect.top > popout.barEdgeY);
            verify(popout.panelRect.right <= popout.width);
        }
    }
}
