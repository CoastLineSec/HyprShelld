pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "LoginSettings"
    when: windowShown
    Component { id: harness; LockLoginHarness {} }
    Component { id: barClock; TimeWidget { clockRunning: false } }
    function fixture(properties = {}) {
        const window = createTemporaryObject(harness, testCase, properties);
        verify(window !== null);
        ShellTime.preferenceProvider = window.configuration;
        waitForRendering(window.page);
        return window;
    }
    function cleanup() { ShellTime.preferenceProvider = null; }
    function card(w) { return findChild(w.page, "loginSettingsCard"); }
    function reveal(w, control) {
        waitForRendering(w.page, 100);
        const scroll = findChild(w.page, "lockLoginOptions").contentItem;
        const point = control.mapToItem(scroll.contentItem, 0, 0);
        scroll.contentY = Math.max(0, Math.min(point.y - 8, scroll.contentHeight - scroll.height));
        tryVerify(() => control.mapToItem(scroll, 0, 0).y >= 0
            && control.mapToItem(scroll, 0, control.height).y <= scroll.height + 1);
    }
    function enroll(w, mode = "manual") {
        w.loginRuntime.available = true;
        w.loginRuntime.callerEnrolled = true;
        w.loginRuntime.enrolledUid = "1000";
        w.loginRuntime.mode = mode;
        w.loginRuntime.publicationStatus = "pending";
    }
    function publicAppearance() {
        return {layout: LockLayout.defaults(), time: {hourCycle: "12h", locale: "en-US", leadingZero: true, showPeriod: true, showSeconds: true},
            fontFamily: "Sans", iconTheme: "", borderEnabled: true, borderWidth: 5, cornerRadius: 12,
            effectiveMode: "light", configRevision: "33", wallpaperSource: "", wallpaperFit: "contain",
            palette: {canvas: "#eeeeee", card: "#dddddd", onSurface: "#111111", primary: "#ff0044", outline: "#555555"}};
    }
    function test_missingCompanionIsReadOnly() {
        const w = fixture();
        verify(!findChild(w.page, "enrollLoginAutomatic").visible);
        verify(!findChild(w.page, "enableLoginAtBoot").visible);
        verify(findChild(w.page, "loginActivationStatus").text.includes("cannot be checked"));
        compare(w.loginRuntime.adminCount, 0);
        compare(w.loginRuntime.publishCount, 0);
        compare(w.runtime.requestCount, 0);
        const refresh = findChild(w.page, "refreshLoginStatus");
        reveal(w, refresh); mouseClick(refresh);
        compare(w.loginRuntime.refreshCount, 1);
    }
    function test_enrollmentIsCancelFirstAndCapturesRevision() {
        const w = fixture();
        w.loginRuntime.available = true;
        card(w).confirm("enroll", "automatic");
        const dialog = findChild(w.page, "loginConfirmation");
        tryCompare(dialog, "opened", true);
        tryVerify(() => findChild(w.page, "cancelLoginChange").activeFocus);
        compare(w.loginRuntime.adminCount, 0);
        mouseClick(findChild(w.page, "cancelLoginChange"));
        tryCompare(dialog, "opened", false);
        compare(w.loginRuntime.adminCount, 0);
        card(w).confirm("enroll", "manual");
        tryCompare(dialog, "opened", true);
        const confirm = findChild(w.page, "confirmLoginChange");
        tryVerify(() => confirm.enabled && findChild(w.page, "cancelLoginChange").activeFocus);
        waitForRendering(confirm, 100);
        mouseClick(confirm);
        tryCompare(w.loginRuntime, "adminCount", 1);
        compare(w.loginRuntime.lastAction, "enroll");
        compare(w.loginRuntime.lastMode, "manual");
        compare(w.loginRuntime.expectedRevision, "7");
    }
    function test_confirmationCannotFollowChangedState() {
        const w = fixture();
        w.loginRuntime.available = true;
        card(w).confirm("enable");
        const dialog = findChild(w.page, "loginConfirmation");
        tryCompare(dialog, "opened", true);
        w.loginRuntime.revisionToken = "8";
        verify(!findChild(w.page, "confirmLoginChange").enabled);
        verify(findChild(w.page, "loginConfirmationConflict").visible);
        card(w).submit();
        compare(w.loginRuntime.adminCount, 0);
        dialog.close();
    }
    function test_publicationUsesSavedAppearanceOnly() {
        const w = fixture(); enroll(w);
        const publish = findChild(w.page, "publishLoginAppearance");
        reveal(w, publish); mouseClick(publish);
        compare(w.loginRuntime.publishCount, 1);
        compare(w.loginRuntime.adminCount, 0);
        w.page.change("backgroundDim", 0.4);
        verify(w.page.draftDirty);
        verify(!publish.enabled);
        w.page.load();
        verify(publish.enabled);
        w.loginRuntime.publicationStatus = "preparing";
        verify(!publish.enabled);
        w.loginRuntime.publicationStatus = "unavailable";
        verify(!publish.enabled);
        verify(findChild(w.page, "loginPublicationError").visible);
    }
    function test_publicationTimestampFollowsSharedTimeFormat() {
        const w = fixture(); enroll(w);
        const publishedAt = new Date(2026, 8, 14, 13, 7, 9).toISOString();
        w.loginRuntime.publishedAt = publishedAt;
        w.loginRuntime.publishedAppearance = publicAppearance();
        w.loginRuntime.published = true;
        const status = findChild(w.page, "loginPublicationStatus");
        w.configuration.timeHourCycle = "12h";
        verify(status.text.replace(/\s/g, " ").includes("1:07:09 PM"), JSON.stringify(status.text));
        verify(!status.text.includes(publishedAt));
        w.configuration.timeHourCycle = "24h";
        verify(status.text.includes("13:07:09"));
        verify(!status.text.includes("PM"));
        const english = status.text;
        w.configuration.timeLocale = "ar-EG";
        verify(status.text !== english);
        verify(status.text.includes(ShellTime.formatDateTime(new Date(publishedAt))));
        compare(w.loginRuntime.publishedAt, publishedAt);
        compare(w.loginRuntime.publishCount, 0);
        compare(w.configuration.saveCount, 0);
    }
    function test_selectionAndSharingAreIndependent() {
        const w = fixture(); enroll(w, "automatic");
        verify(findChild(w.page, "enableLoginAtBoot").visible);
        w.loginRuntime.enabled = true;
        w.loginRuntime.activationState = "enabled";
        w.loginRuntime.restoreAvailable = true;
        verify(findChild(w.page, "restorePreviousLogin").visible);
        card(w).confirm("revoke");
        const dialog = findChild(w.page, "loginConfirmation");
        tryCompare(dialog, "opened", true);
        card(w).submit();
        compare(w.loginRuntime.lastAction, "revoke");
        compare(w.loginRuntime.publishCount, 0);
        w.loginRuntime.activationState = "conflict";
        verify(!findChild(w.page, "restorePreviousLogin").enabled);
    }
    function test_publishedPreviewDoesNotTrackCurrentDraft() {
        const w = fixture(); enroll(w);
        w.loginRuntime.publishedAppearance = publicAppearance();
        w.loginRuntime.published = true;
        w.page.wallpaper = { source: ShellTheme.logo, fit: "tile", imageSize: Qt.size(48, 48) };
        w.page.desktop = {
            bar: { borderDraftEnabled: true, borderDraftWidth: 2, borderDraftRadius: 21 },
            fontFamily: "Monospace", iconTheme: ShellTheme.iconTheme,
            colorFor: (mode, role) => role === "primary" ? Qt.color("#1166cc") : ShellTheme.colorFor(mode, role)
        };
        const preview = findChild(w.page, "lockLoginPreview");
        compare(preview.wallpaperSource, ShellTheme.logo);
        compare(preview.wallpaperFit, "tile");
        compare(preview.borderWidth, 2);
        compare(preview.cornerRadius, 21);
        compare(preview.previewFont, "Monospace");
        compare(String(preview.previewPrimary), "#1166cc");
        w.page.previewMode = "published";
        verify(preview.visible);
        verify(!preview.editable);
        compare(preview.desktop, null);
        compare(preview.wallpaperSource.toString(), "");
        compare(preview.previewFont, "Sans");
        compare(preview.cornerRadius, 12);
        compare(preview.publishedAppearance.configRevision, "33");
        compare(preview.wallpaperFit, "contain");
        compare(preview.borderWidth, 5);
        w.page.change("backgroundDim", 0.4);
        compare(preview.settings.backgroundDim, LockLayout.defaults().backgroundDim);
        compare(String(preview.previewPrimary), "#ff0044");
        w.loginRuntime.publishedAppearance = ({});
        w.loginRuntime.available = false;
        verify(!preview.visible);
        verify(findChild(w.page, "publishedLoginPreviewUnavailable").visible);
    }
    function test_barAndDraftFollowPreferencesWhilePublishedClockStaysIndependent() {
        const w = fixture();
        enroll(w);
        const snapshot = publicAppearance();
        w.loginRuntime.publishedAppearance = snapshot;
        w.loginRuntime.published = true;
        const preview = findChild(w.page, "lockLoginPreview");
        const sample = new Date(2026, 11, 10, 15, 7, 9);
        const bar = createTemporaryObject(barClock, w.contentItem, {currentTime: sample});
        compare(bar.timeText, "15:07");
        compare(preview.formatClock(sample, false), bar.timeText);

        w.page.previewMode = "published";
        compare(preview.formatClock(sample, snapshot.time.showSeconds).replace(/\s/g, " "), "03:07:09 PM");
        w.configuration.timeLocale = "fi_FI";
        w.configuration.timeHourCycle = "12h";
        w.configuration.timeShowPeriod = false;
        w.configuration.timeShowSeconds = true;
        compare(bar.timeText, "3.07.09");
        compare(preview.formatClock(sample, snapshot.time.showSeconds).replace(/\s/g, " "), "03:07:09 PM");

        w.page.previewMode = "login";
        compare(preview.formatClock(sample, true), bar.timeText);
        w.configuration.timeShowSeconds = false;
        w.configuration.timeLeadingZero = true;
        w.page.previewMode = "lock";
        compare(bar.timeText, "03.07");
        compare(preview.formatClock(sample, false), bar.timeText);
        compare(w.loginRuntime.publishCount, 0);
    }
    function test_narrowRtlTargets_data() { return [{tag: "ltr", rtl: false}, {tag: "rtl", rtl: true}]; }
    function test_publicWallpaperVisibleWithoutShaderEffects() {
        const w = fixture(); enroll(w);
        const appearance = publicAppearance();
        appearance.wallpaperSource = Qt.resolvedUrl("../../data/wallpaper/backgrounds/quiet-peaks-dark.png");
        w.loginRuntime.publishedAppearance = appearance;
        w.loginRuntime.published = true;
        w.page.previewMode = "published";
        const preview = findChild(w.page, "lockLoginPreview");
        const wallpaper = findChild(w.page, "lockPreviewWallpaper");
        tryCompare(wallpaper, "status", Image.Ready);
        compare(wallpaper.visible, !preview.blurPreviewSupported);
    }
    function test_narrowRtlTargets(data) {
        const w = fixture({width: 423, height: 480}); enroll(w);
        w.page.LayoutMirroring.enabled = data.rtl;
        w.page.LayoutMirroring.childrenInherit = true;
        const c = card(w);
        for (const name of ["loginPublicationMode", "publishLoginAppearance", "revokeLoginSharing", "enableLoginAtBoot", "refreshLoginStatus"]) {
            const control = findChild(w.page, name);
            reveal(w, control);
            verify(control.height >= 44, name);
            verify(control.mapToItem(c, 0, 0).x >= 0, name);
            verify(control.mapToItem(c, control.width, 0).x <= c.width + 1, name);
        }
        card(w).confirm("enable");
        const dialog = findChild(w.page, "loginConfirmation");
        tryCompare(dialog, "opened", true);
        verify(dialog.width <= w.width);
        verify(dialog.height <= w.height);
        verify(findChild(w.page, "confirmLoginChange").height >= 44);
        dialog.close();
    }
}
