pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "IdleLockingSettings"
    when: windowShown
    Component { id: harness; LockLoginHarness {} }
    function fixture(properties = {}) {
        const window = createTemporaryObject(harness, testCase, properties);
        verify(window !== null);
        waitForRendering(window.page);
        return window;
    }
    function card(window) { return findChild(window.page, "idleLockingCard"); }
    function reveal(window, control) {
        // Visibility changes can add the retry button to the layout this frame.
        waitForRendering(window.page);
        const scroll = findChild(window.page, "lockLoginOptions");
        const flickable = scroll.contentItem;
        const point = control.mapToItem(flickable.contentItem, 0, 0);
        flickable.contentY = Math.max(0, Math.min(point.y - 8, flickable.contentHeight - flickable.height));
        waitForRendering(window.page);
        verify(control.mapToItem(flickable, 0, 0).y >= 0);
        verify(control.mapToItem(flickable, 0, control.height).y <= flickable.height + 1);
    }
    function test_disabledAndOpeningIsReadOnly() {
        const w = fixture();
        compare(card(w).draft.enabled, false);
        compare(card(w).draft.timeoutMinutes, 5);
        verify(!findChild(w.page, "idleLockTimeout").enabled);
        verify(!findChild(w.page, "idleLockBeforeSleep").enabled);
        compare(w.configuration.idleSaveCount, 0);
        compare(w.runtime.requestCount, 0);
        compare(w.idleRuntime.retryCount, 0);
    }
    function test_keyOrderDoesNotCreateDraftOrConflict() {
        const w = fixture();
        // QDBus QVariantMap projections need not retain the editor's key order.
        w.configuration.idleLockSettings = {enabled: false, lockBeforeSleep: true, timeoutMinutes: 5, version: 1};
        verify(!card(w).dirty);
        card(w).draft = card(w).defaults();
        verify(!card(w).dirty);
        card(w).change("enabled", true);
        w.configuration.idleLockSettings = {timeoutMinutes: 5, version: 1, lockBeforeSleep: true, enabled: false};
        w.configuration.revisionToken = "2";
        w.configuration.revisionChanged();
        verify(card(w).dirty);
        verify(!card(w).conflict);
        compare(card(w).revision, "2");
        card(w).save();
        compare(w.configuration.expectedRevision, "2");
        compare(w.configuration.idleSaveCount, 1);
        verify(!card(w).dirty);
    }
    function test_explicitEnableAndSave() {
        const w = fixture();
        const toggle = findChild(w.page, "idleLockEnabled");
        reveal(w, toggle);
        mouseClick(toggle);
        verify(card(w).draft.enabled);
        compare(w.configuration.idleSaveCount, 0);
        verify(findChild(w.page, "idleLockTimeout").enabled);
        card(w).change("timeoutMinutes", 19);
        card(w).change("lockBeforeSleep", false);
        const save = findChild(w.page, "saveIdleLock");
        reveal(w, save);
        mouseClick(save);
        compare(w.configuration.idleSaveCount, 1);
        compare(w.configuration.idleLockSettings.timeoutMinutes, 19);
        compare(w.configuration.idleLockSettings.lockBeforeSleep, false);
        compare(card(w).dirty, false);
        compare(w.runtime.requestCount, 0);
    }
    function test_disableRetainsChoicesAndNeverUnlocks() {
        const w = fixture();
        card(w).change("enabled", true);
        card(w).change("timeoutMinutes", 37);
        card(w).save();
        card(w).change("enabled", false);
        card(w).save();
        compare(w.configuration.idleLockSettings.timeoutMinutes, 37);
        compare(w.configuration.idleLockSettings.lockBeforeSleep, true);
        compare(w.runtime.requestCount, 0);
        compare(w.idleRuntime.retryCount, 0);
    }
    function test_conflictAndUnrelatedRevision() {
        const w = fixture();
        card(w).change("enabled", true);
        w.configuration.revisionToken = "2";
        w.configuration.revisionChanged();
        compare(card(w).revision, "2");
        verify(!card(w).conflict);
        w.configuration.idleLockSettings = {version: 1, enabled: false, timeoutMinutes: 23, lockBeforeSleep: false};
        verify(card(w).conflict);
        verify(card(w).draft.enabled);
        verify(!card(w).editable);
        card(w).save();
        compare(w.configuration.idleSaveCount, 0);
        card(w).load();
        compare(card(w).draft.timeoutMinutes, 23);
        verify(!card(w).conflict);
    }
    function test_failedSaveAndOutageRetainDraft() {
        const w = fixture();
        w.configuration.autoAccept = false;
        card(w).change("enabled", true);
        card(w).save();
        w.configuration.failIdle();
        verify(card(w).dirty);
        compare(card(w).errorText, "Fixture locking save failed");
        w.configuration.available = false;
        verify(!card(w).editable);
        w.configuration.available = true;
        verify(card(w).dirty);
        verify(card(w).draft.enabled);
    }
    function test_resetRequiresSaveAndRetryUsesSavedState() {
        const w = fixture();
        card(w).change("enabled", true);
        card(w).save();
        w.idleRuntime.errorText = "Another idle manager is running.";
        const retry = findChild(w.page, "retryIdleLock");
        reveal(w, retry);
        verify(retry.enabled);
        mouseClick(retry);
        compare(w.idleRuntime.retryCount, 1);
        const reset = findChild(w.page, "resetIdleLock");
        reveal(w, reset);
        mouseClick(reset);
        verify(!card(w).draft.enabled);
        verify(w.configuration.idleLockSettings.enabled);
        compare(w.configuration.idleSaveCount, 1);
        verify(!retry.enabled);
    }
    function test_retryVisibleForRuntimeFailureWithoutTransportError() {
        const w = fixture();
        card(w).change("enabled", true);
        card(w).save();
        w.idleRuntime.runtimeStatus = "external-owner";
        w.idleRuntime.statusText = "Another idle manager is running.";
        compare(w.idleRuntime.errorText, "");
        const retry = findChild(w.page, "retryIdleLock");
        verify(retry.visible);
        reveal(w, retry);
        verify(retry.enabled);
        mouseClick(retry);
        compare(w.idleRuntime.retryCount, 1);
        w.idleRuntime.runtimeStatus = "running";
        verify(!retry.visible);
    }
    function test_minimumWindow_data() { return [{tag: "ltr", rtl: false}, {tag: "rtl", rtl: true}]; }
    function test_minimumWindow(data) {
        const w = fixture({width: 423, height: 480});
        w.page.LayoutMirroring.enabled = data.rtl;
        w.page.LayoutMirroring.childrenInherit = true;
        card(w).change("enabled", true);
        const scroll = findChild(w.page, "lockLoginOptions");
        verify(scroll.height >= 100);
        verify(scroll.contentItem.contentWidth <= scroll.width + 1);
        for (const name of ["idleLockEnabled", "idleLockTimeout", "idleLockBeforeSleep", "saveIdleLock", "resetIdleLock"]) {
            const control = findChild(w.page, name);
            reveal(w, control);
            verify(control.height >= 44);
        }
    }
}
