import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings

TestCase {
    name: "DisplayArrangement"
    when: windowShown

    Component {
        id: windowComponent

        Window {
            width: 960
            height: 900
            visible: true
            property alias page: page

            Settings.DisplaysPage {
                id: page
                anchors.fill: parent
                serviceAvailable: true
                writable: true
                sharedApplySafe: true
                revision: 7
                appliedRevision: 7
                managementState: "managed"
                applyState: "current"
                loadState: "normal"
                topologyDigest: "a".repeat(64)
            }
        }
    }

    function monitor(number, width, height, scale, x, y, transform = 0) {
        return { selector: "DP-" + number, enabled: true, width, height, scale, x, y, transform,
            refreshRate: 60, make: "Example", model: "Panel " + number, mirrorOf: "",
            modes: [{width, height, refreshRate: 60, managedMode: width + "x" + height + "@60"}] };
    }

    function mixed() {
        return [monitor(1, 3840, 2160, 2, 0, 0), monitor(2, 2560, 1440, 1.25, 2250, -180)];
    }

    function openPage(displays, width = 960, automatic = false, saved = null) {
        const window = createTemporaryObject(windowComponent, this, {width});
        verify(window !== null);
        const page = window.page;
        page.connectedDisplays = displays;
        const records = displays.map(d => page.defaultRecord(d, "display-" + d.selector));
        if (automatic) {
            records[1].position = "auto-center-left";
            records[1].scale = "auto";
        }
        page.snapshot = {monitors: saved ?? records};
        page.synchronizeDraft(false);
        waitForRendering(page);
        wait(20);
        return page;
    }

    function canvas(page) {
        return findChild(page, "displayTopologyPreview");
    }

    function tile(page, selector = "DP-2") {
        return findChild(page, "displayBackdrop-" + selector).parent;
    }

    function test_clickPreservesAutomaticPosition() {
        const page = openPage(mixed(), 960, true);
        const display = tile(page);
        mouseClick(display, display.width / 2, display.height / 2);
        compare(page.selectedOutputId, "display-DP-2");
        compare(page.selectedOutput.position, "auto-center-left");
        verify(!page.draftDirty);
    }

    function test_observedAutomaticOriginAndScale() {
        const displays = mixed();
        displays[1].x = -2048;
        displays[1].y = -36;
        const page = openPage(displays, 960, true);
        const second = page.previewOutputs[1];
        compare(second.x, -2048);
        compare(second.y, -36);
        compare(second.width, 2048);
        compare(second.height, 1152);
    }

    function test_invalidContactCannotBeTested() {
        const page = openPage(mixed());
        page.setOutputPosition("display-DP-2", 1919, 0);
        verify(!page.previewEnabled, "One pixel of overlap");
        page.setOutputPosition("display-DP-2", 1920, 1080);
        verify(!page.previewEnabled, "Only a shared corner");
        page.setOutputPosition("display-DP-2", 1921, 1080);
        verify(page.previewEnabled, "Deliberate gaps are allowed");
    }

    function test_focusRefreshDoesNotLoseDraft() {
        const displays = mixed();
        const page = openPage(displays);
        page.setOutputPosition("display-DP-2", 1920, -36);
        const refreshed = page.clone(displays);
        refreshed[0].focused = true;
        page.connectedDisplays = refreshed;
        verify(page.draftDirty);
        compare(page.draftOutputs[1].position, "1920x-36");
    }

    function test_failedRollbackTakesPrecedenceOverMissingDiscovery() {
        const page = openPage(mixed());
        page.serviceAvailable = false;
        page.confirmationState = "failed";
        verify(findChild(page, "displayConfirmationTitle").text.includes("recovery"));
        verify(findChild(page, "displayConfirmationMessage").text.includes("could not be verified"));
        verify(!page.controlsEnabled);
        verify(!findChild(page, "confirmDisplayConfigurationButton").visible);
    }

    function test_drag_data() {
        const rows = [];
        for (const width of [456, 960]) {
            for (const [name, y] of [["top", 0], ["center", -36], ["bottom", -72], ["portrait", -484]])
                rows.push({tag: name + "-" + width, width, y, rotated: name === "portrait"});
        }
        return rows;
    }

    function press(page) {
        const c = canvas(page);
        const d = tile(page);
        const p = d.mapToItem(c, d.width * 0.35, d.height * 0.6);
        mousePress(c, p.x, p.y);
        verify(c.grab !== null);
        return p;
    }

    function test_drag(data) {
        const displays = mixed();
        displays[1].transform = data.rotated ? 1 : 0;
        const page = openPage(displays, data.width);
        const c = canvas(page);
        // The test runner may have an existing editor preference.
        c.snapEnabled = true;
        const entry = page.previewOutputs[1];
        compare([entry.width, entry.height], data.rotated ? [1152, 2048] : [2048, 1152]);
        const z = c.layout.scale;
        const d = tile(page);
        fuzzyCompare(d.width, entry.width * z, 0.01);
        fuzzyCompare(d.height, entry.height * z, 0.01);
        const anchor = press(page);
        const left = c.layout.left;
        const x = anchor.x + (1920 - entry.x) * z + 2;
        const y = anchor.y + (data.y - entry.y) * z;
        mouseMove(c, x, y, 10, Qt.LeftButton);
        compare(c.layout.scale, z);
        compare(c.layout.left, left);
        compare(c.candidate.x, 1920);
        compare(c.candidate.y, data.y);
        verify(findChild(c, "horizontalGuide").visible);
        verify(findChild(c, "verticalGuide").visible);
        verify(!page.draftDirty);
        mouseRelease(c, x, y);
        const position = "1920x" + data.y;
        compare(page.draftOutputs[1].position, position);
        verify(page.previewEnabled);
        let submitted = null;
        page.previewRequested.connect((outputs, seconds) => {
            compare(seconds, 15);
            submitted = outputs;
        });
        findChild(page, "previewDisplayConfigurationButton").clicked();
        verify(submitted);
        page.confirmationState = "awaiting-confirmation";
        verify(!page.controlsEnabled);
        page.snapshot = {monitors: submitted};
        page.confirmationState = "idle";
        verify(!page.draftDirty);
        const reopened = openPage(displays, data.width, false, page.snapshot.monitors);
        compare(reopened.draftOutputs[1].position, position);
        compare(reopened.previewOutputs[1].y, data.y);
        compare(reopened.history.length, 0);
    }

    function test_clickJitterEscapeAndCrossing() {
        const page = openPage(mixed(), 960, true);
        const c = canvas(page);
        let p = press(page);
        mouseMove(c, p.x + 2, p.y + 1, 10, Qt.LeftButton);
        mouseRelease(c, p.x + 2, p.y + 1);
        verify(!page.draftDirty);
        p = press(page);
        mouseMove(c, 60, 100, 10, Qt.LeftButton);
        verify(c.dragging);
        verify(c.candidate.overlaps);
        keyClick(Qt.Key_Escape);
        verify(!c.dragging);
        mouseRelease(c, 60, 100);
        verify(!page.draftDirty);
        press(page);
        mouseMove(c, 60, 100, 10, Qt.LeftButton);
        mouseRelease(c, 60, 100);
        compare(page.selectedOutput.position, "auto-center-left");
        verify(!page.draftDirty);
        verify(!!c.rejection);
    }

    function test_keyboardManualAndUndo() {
        const page = openPage(mixed(), 960, true);
        const c = canvas(page);
        page.selectedOutputId = "display-DP-2";
        c.forceActiveFocus();
        keyClick(Qt.Key_Left);
        compare(page.selectedOutput.position, "2249x-180");
        keyClick(Qt.Key_Down);
        compare(page.selectedOutput.position, "2249x-179");
        page.undo();
        compare(page.selectedOutput.position, "2249x-180");
        page.undo();
        verify(!page.draftDirty);
        const automatic = findChild(page, "displayAutomaticPositionCheckBox");
        automatic.click();
        compare(page.selectedOutput.position, "2250x-180");
        const x = findChild(page, "displayPositionXSpinBox");
        x.value = 1921;
        x.valueModified();
        compare(page.selectedOutput.position, "1921x-180");
        const changed = page.clone(page.selectedOutput);
        changed.vrr = 1;
        page.replaceOutput(changed);
        findChild(page, "resetDisplayLayout").click();
        compare(page.selectedOutput.position, "auto-center-left");
        compare(page.selectedOutput.vrr, 1);
        page.undo();
        compare(page.selectedOutput.position, "1921x-180");
        findChild(page, "discardDisplayDraftButton").click();
        verify(!page.draftDirty);
        compare(page.history.length, 0);
    }

    function test_bypassAndPreference() {
        const page = openPage(mixed());
        const c = canvas(page);
        const toggle = findChild(page, "snapDisplaysSwitch");
        const original = toggle.checked;
        try {
            for (const shift of [true, false]) {
                if (toggle.checked !== shift)
                    toggle.click();
                compare(c.snapEnabled, shift);
                const mods = shift ? Qt.ShiftModifier : Qt.NoModifier;
                const p = press(page);
                const x = p.x - 330 * c.layout.scale + 4;
                mouseMove(c, x, p.y, 10, Qt.LeftButton, mods);
                compare(c.candidate.xGuide, null);
                const exact = c.candidate.x;
                verify(exact > 1920);
                mouseRelease(c, x, p.y, Qt.LeftButton, mods);
                compare(page.selectedOutput.position, exact + "x-180");
                page.undo();
            }
        } finally {
            if (toggle.checked !== original)
                toggle.click();
        }
    }

    function test_cancelOnInventoryAndStateChanges() {
        for (const change of ["unplug", "rotate", "external", "busy", "ownership", "digest"]) {
            const displays = mixed();
            const page = openPage(displays);
            const c = canvas(page);
            const p = press(page);
            mouseMove(c, p.x - 25, p.y, 10, Qt.LeftButton);
            verify(c.dragging);
            if (change === "unplug")
                page.connectedDisplays = displays.slice(0, 1);
            if (change === "rotate") {
                const changed = page.clone(displays);
                changed[0].transform = 1;
                page.connectedDisplays = changed;
            }
            if (change === "external") {
                const snapshot = page.clone(page.snapshot);
                snapshot.monitors[1].position = "3025x0";
                page.snapshot = snapshot;
            }
            if (change === "busy")
                page.busy = true;
            if (change === "ownership")
                page.managementState = "unmanaged";
            if (change === "digest")
                page.topologyDigest = "b".repeat(64);
            verify(!c.dragging, change);
            mouseRelease(c, p.x - 25, p.y);
            verify(!page.draftDirty, change);
            verify(!page.previewEnabled);
        }
    }

    function test_mirrorAndDisabledAreNotTargets() {
        const displays = mixed();
        const mirror = monitor(3, 7680, 4320, 1, 0, 0);
        mirror.mirrorOf = "DP-1";
        const off = monitor(4, 1920, 1080, 1, -40000, 0);
        off.enabled = false;
        const page = openPage(displays.concat([mirror, off]));
        const c = canvas(page);
        compare(c.independent.length, 2);
        compare(c.layout.minimumX, 0);
        verify(!tile(page, "DP-3").visible);
        verify(!tile(page, "DP-4").visible);
        const p = press(page);
        compare(c.grab.others.length, 1);
        mouseRelease(c, p.x, p.y);
        page.setOutputPosition("display-DP-1", -100, 40);
        compare(page.draftOutputs[2].position, "-100x40");
        verify(page.previewEnabled);
    }

    function test_estimatesAndFullLogicalBounds() {
        const displays = mixed();
        delete displays[1].x;
        delete displays[1].y;
        const page = openPage(displays, 456, true);
        const second = page.previewOutputs[1];
        verify(second.estimated);
        compare([second.x, second.y], [-2048, -36]);
        const changed = page.clone(page.draftOutputs[1]);
        changed.position = "auto-center-up";
        changed.reserved = [200, 40, 100, 0];
        page.replaceOutput(changed);
        const above = page.previewOutputs[1];
        verify(above.estimated);
        compare([above.x, above.y, above.width, above.height], [-64, -1152, 2048, 1152]);
        compare(page.draftOutputs[1].position, "auto-center-up");
    }

    function test_autoReflowsAfterAnotherDisplayResizes() {
        const displays = mixed();
        displays[1].x = 1920;
        displays[1].y = 0;
        const page = openPage(displays);
        const snapshot = page.clone(page.snapshot);
        snapshot.monitors[1].position = "auto-right";
        page.snapshot = snapshot;
        verify(!page.previewOutputs[1].estimated);
        const first = page.clone(page.draftOutputs[0]);
        first.scale = 1;
        page.replaceOutput(first);
        compare(page.previewOutputs[1].x, 3840);
        verify(page.previewOutputs[1].estimated);
        compare(page.draftOutputs[1].position, "auto-right");
        verify(page.previewEnabled);
        page.undo();
        compare(page.previewOutputs[1].x, 1920);
        verify(!page.previewOutputs[1].estimated);
    }

    function test_screenChangeWaitsForVisibleIdlePage() {
        const page = openPage(mixed());
        let refreshed = 0;
        page.refreshRequested.connect(() => refreshed++);
        const c = canvas(page);
        const p = press(page);
        mouseMove(c, p.x - 25, p.y, 10, Qt.LeftButton);
        verify(c.dragging);
        page.busy = true;
        Application.screensChanged();
        verify(!c.dragging);
        verify(!page.controlsEnabled);
        mouseRelease(c, p.x - 25, p.y);
        page.visible = false;
        wait(180);
        compare(refreshed, 0);
        page.busy = true;
        page.visible = true;
        wait(180);
        compare(refreshed, 0);
        page.busy = false;
        tryVerify(() => refreshed === 1);
        verify(!page.draftDirty);
    }

    function test_liveGeometryDriftIsIdentified() {
        const page = openPage(mixed());
        const displays = mixed();
        displays[1].transform = 1;
        page.connectedDisplays = displays;
        verify(page.previewOutputs[1].differs);
        verify(!page.draftDirty);
        page.connectedDisplays = mixed();
        verify(!page.previewOutputs[1].differs);
    }

    function test_confirmationStartsWithFreshTime() {
        const page = openPage(mixed());
        page.countdownNowMs = Date.now() - 300000;
        page.confirmationDeadlineMs = Date.now() + 15000;
        page.confirmationState = "awaiting-confirmation";
        compare(page.confirmationSecondsRemaining, 15);
    }

    function test_confirmationDuringInventoryRefresh() {
        const page = openPage(mixed());
        page.confirmationDeadlineMs = Date.now() + 15000;
        page.confirmationState = "awaiting-confirmation";
        page.confirmationOwned = true;
        page.serviceAvailable = false;
        const title = findChild(page, "displayConfirmationTitle");
        const message = findChild(page, "displayConfirmationMessage");
        const keep = findChild(page, "confirmDisplayConfigurationButton");
        const revert = findChild(page, "revertDisplayConfigurationButton");
        verify(keep.visible && keep.enabled && revert.visible && revert.enabled);
        compare(title.text, "Keep these display settings?");
        verify(message.text.includes("Reverting automatically"));
        page.confirmationOwned = false;
        compare(title.text, "Display confirmation is unavailable");
        verify(!keep.visible && !revert.visible);
        page.confirmationState = "reverting";
        compare(title.text, "Restoring your displays…");
        page.confirmationState = "committing";
        compare(title.text, "Saving your display settings…");
    }
}
