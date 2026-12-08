import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase

    name: "BarWidgetPopout"
    when: windowShown
    visible: true
    width: 640
    height: 320

    Component {
        id: popoutComponent
        BarWidgetPopout {
            width: 640
            height: 320
            anchorX: 260
            anchorWidth: 60
            barEdgeY: 48
        }
    }

    function makePopout(properties) {
        const popout = createTemporaryObject(popoutComponent, testCase, properties || {});
        verify(popout !== null);
        return popout;
    }

    function currentBounds(popout) {
        const panel = popout.panelItem;
        return Qt.rect(panel.x, panel.y, panel.width, panel.height);
    }

    function test_contactBeforeGapAndBeforeCollapse() {
        const popout = makePopout();
        const panel = popout.panelItem;
        verify(!panel.visible);
        popout.requestedOpen = true;
        tryVerify(() => panel.height > 0 && panel.height < 88 && panel.y === 48);
        verify(Math.abs(panel.x + panel.width / 2 - 260) <= 0.5);
        compare(popout.topRadius, 0);
        tryCompare(popout, "progress", 1);
        compare(panel.y, 56);
        compare(panel.width, 224);
        compare(panel.height, 88);
        compare(popout.topRadius, popout.bottomRadius);

        popout.requestedOpen = false;
        tryVerify(() => panel.height > 0 && panel.height < 88 && panel.y === 48);
        compare(popout.topRadius, 0);
        tryCompare(popout, "progress", 0);
        verify(!panel.visible);
    }

    Component {
        id: populatedCenter
        NotificationCenter {
            objectName: "motionCenter"
            available: true
            entries: ListModel {
                ListElement {
                    entryKey: "mail"
                    entryAppName: "Calendar"
                    entrySummary: "Mailbox"
                    entryBody: "Meeting today"
                }
            }
        }
    }

    function test_sideCenterKeepsFittedContentDuringClose_data() {
        return [
            { tag: "standalone left", edge: "left", region: "center", framed: false },
            { tag: "standalone right", edge: "right", region: "right", framed: false },
            { tag: "frame upper left", edge: "left", region: "left", framed: true },
            { tag: "frame lower right", edge: "right", region: "right", framed: true }
        ];
    }

    function test_sideCenterKeepsFittedContentDuringClose(data) {
        const popout = makePopout({ width: 640, height: 540, barEdge: data.edge,
            preferredPanelWidth: 352, preferredPanelHeight: 360, attachment: data.region,
            contentComponent: populatedCenter, connectedFrame: data.framed,
            requestedOpen: true, reducedMotion: true });
        const center = findChild(popout, "motionCenter");
        verify(center !== null);
        tryVerify(() => !!findChild(center, "notificationRow-mail"));
        compare(center.width, 352);
        compare(center.height, 360);
        popout.reducedMotion = false;
        popout.requestedOpen = false;
        tryVerify(() => popout.panelRect.height > 0 && popout.panelRect.height < 220);
        compare(center.width, 352);
        compare(center.height, 360);
        tryCompare(popout, "progress", 0);
        verify(!popout.panelItem.visible);
        popout.reducedMotion = true;
        popout.requestedOpen = true;
        compare(popout.progress, 1);
        verify(findChild(center, "notificationRow-mail") !== null);
    }

    function test_reversingUsesCurrentPosition() {
        const popout = makePopout();
        popout.requestedOpen = true;
        tryVerify(() => popout.progress > 0.4 && popout.progress < 1);
        const halfwayOut = popout.progress;
        popout.requestedOpen = false;
        compare(popout.progress, halfwayOut);
        tryVerify(() => popout.progress < halfwayOut && popout.progress > 0);
        const halfwayBack = popout.progress;
        popout.requestedOpen = true;
        compare(popout.progress, halfwayBack);
        tryCompare(popout, "progress", 1);
    }

    function test_reducedMotionAppliesImmediatelyAndStopsTravel() {
        const popout = makePopout({reducedMotion: true});
        popout.requestedOpen = true;
        compare(popout.progress, 1);
        popout.reducedMotion = false;
        popout.requestedOpen = false;
        tryVerify(() => popout.progress > 0 && popout.progress < 1);
        popout.requestedOpen = true;
        popout.reducedMotion = true;
        compare(popout.progress, 1);
        compare(popout.panelItem.y, 56);
        popout.requestedOpen = false;
        compare(popout.progress, 0);
        verify(!popout.panelItem.visible);
        wait(320);
        compare(popout.progress, 0);
    }

    function test_fitAndPlacement_data() {
        return [
            {tag: "left edge", width: 400, height: 180, x: 14, y: 40, panelX: 0, panelY: 48, panelW: 224, panelH: 88},
            {tag: "right edge", width: 400, height: 180, x: 394, y: 40, panelX: 176, panelY: 48, panelW: 224, panelH: 88},
            {tag: "short preview", width: 153, height: 68, x: 115, y: 42, panelX: 0, panelY: 48, panelW: 153, panelH: 20},
            {tag: "no usable height", width: 240, height: 30, x: 3, y: 40, panelX: 0, panelY: 30, panelW: 224, panelH: 0}
        ];
    }

    function test_fitAndPlacement(data) {
        const popout = makePopout({width: data.width, height: data.height, anchorX: data.x,
                                   barEdgeY: data.y, requestedOpen: true, reducedMotion: true});
        const panel = popout.panelItem;
        compare(panel.x, data.panelX);
        compare(panel.y, data.panelY);
        compare(panel.width, data.panelW);
        compare(panel.height, data.panelH);
        compare(panel.visible, panel.height > 0);
    }

    function test_dockRevealMovesOpenPanel_data() {
        return ["top", "bottom", "left", "right"].map(edge => ({tag: edge, edge}));
    }

    function test_dockRevealMovesOpenPanel(data) {
        const vertical = FrameGeometry.vertical(data.edge);
        const span = vertical ? 480 : 760;
        const depth = vertical ? 760 : 480;
        const popout = makePopout({barEdge: data.edge, width: span, height: depth,
            anchorX: span - 72, anchorWidth: 32, requestedOpen: true, reducedMotion: true});
        const initial = currentBounds(popout);
        const dock = vertical ? Qt.rect(0, 420, 760, 60) : Qt.rect(700, 0, 60, 480);
        popout.standaloneDockRect = FrameGeometry.barRect(data.edge, dock, 760, 480);
        compare(FrameGeometry.screenRect(data.edge, popout.standaloneDockRect, 760, 480), dock);
        const shown = currentBounds(popout);
        compare(shown.right, span - 60 - 8);
        compare(shown.width, initial.width);
        compare(shown.height, initial.height);
        compare(shown.y, initial.y);
        compare(popout.progress, 1);
        verify(popout.requestedOpen);
        popout.standaloneDockRect = Qt.rect(0, 0, 0, 0);
        compare(popout.panelRect, initial);

        popout.standaloneDockRect = FrameGeometry.barRect(data.edge, dock, 760, 480);
        popout.reducedMotion = false;
        popout.requestedOpen = false;
        tryVerify(() => popout.panelRect.height > 0 && popout.panelRect.height < shown.height);
        verify(popout.panelRect.right <= span - 60);
        tryCompare(popout, "progress", 0);
        compare(popout.panelRect.x + popout.panelRect.width / 2, popout.anchorX);
        compare(popout.panelRect.y, popout.barEdgeY);
    }

    function test_compactDockOnlyLimitsIntersectingPanels() {
        const popout = makePopout({anchorX: 40, requestedOpen: true, reducedMotion: true});
        const initial = currentBounds(popout);
        // A short side dock is far down the edge; the sample can use the space above it.
        popout.standaloneDockRect = Qt.rect(8, 160, 58, 64);
        compare(popout.panelRect, initial);
        // A taller panel on the same trigger needs the full span beside that dock.
        popout.preferredPanelHeight = 220;
        compare(popout.panelRect.x, 74);
        compare(popout.panelRect.height, 220);
        // A full-length opposite dock limits height on a short output.
        popout.standaloneDockRect = Qt.rect(0, 200, 640, 58);
        compare(popout.panelRect.bottom, 192);
        compare(popout.panelRect.x, initial.x);
        // The small dock at the far end of that edge does not constrain this panel.
        popout.standaloneDockRect = Qt.rect(450, 200, 112, 58);
        compare(popout.panelRect.height, 220);
        compare(popout.panelRect.x, initial.x);
        popout.standaloneDockRect = Qt.rect(0, 0, 640, 320);
        verify(!popout.hasPanelSpace);
        verify(!popout.panelItem.visible);
    }

    function test_connectedFrameOwnsItsClearance() {
        const popout = makePopout({connectedFrame: true, attachment: "right",
            requestedOpen: true, reducedMotion: true});
        const framed = currentBounds(popout);
        popout.standaloneDockRect = Qt.rect(0, 0, 640, 320);
        compare(popout.panelRect, framed);
        compare(popout.topRadius, 0);
    }

    function test_keyboardAndSampleControlDismiss() {
        const popout = makePopout({requestedOpen: true, reducedMotion: true});
        let dismissals = 0;
        popout.dismissRequested.connect(() => ++dismissals);
        const close = findChild(popout, "closeWidgetPreview");
        verify(close !== null);
        verify(waitForRendering(close));
        close.forceActiveFocus();
        keyClick(Qt.Key_Escape);
        compare(dismissals, 1);
        mouseClick(close, close.width / 2, close.height / 2);
        compare(dismissals, 2);
        popout.requestedOpen = false;
        popout.forceActiveFocus();
        keyClick(Qt.Key_Escape);
        compare(dismissals, 2);
    }
}
