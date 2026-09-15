pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../qml" as Fixture
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "LockLoginVisual"
    when: windowShown
    Component { id: harness; Fixture.LockLoginHarness {} }
    Component { id: typography; Settings.SharedTypographyCard {} }
    Component { id: idleCard; Settings.IdleLockingCard {} }
    Component { id: loginCard; Settings.LoginSettingsCard {} }
    function test_capture_data() {
        const rows = [];
        for (const theme of ["light", "dark"])
            for (const mode of ["lock", "login"])
                for (const size of ["wide", "compact", "compact-rtl"])
                    rows.push({tag: theme + "-" + mode + "-" + size, theme, mode, size});
        return rows;
    }
    function capture(item, name) {
        let complete = false;
        let saved = false;
        item.grabToImage(result => {
            saved = result.saveToFile("/tmp/hsd-lock-login-scale-"
                + Math.round(item.Screen.devicePixelRatio * 100) + "-" + name + ".png");
            complete = true;
        });
        tryVerify(() => complete, 5000);
        verify(saved, name);
    }
    function test_capture(data) {
        ShellTheme.previewMode = data.theme;
        const window = createTemporaryObject(harness, testCase, {
            width: data.size === "wide" ? 780 : 423,
            height: data.size === "wide" ? 900 : 480
        });
        verify(window !== null);
        ShellTime.preferenceProvider = window.configuration;
        window.page.previewMode = data.mode;
        window.page.LayoutMirroring.enabled = data.size === "compact-rtl";
        window.page.LayoutMirroring.childrenInherit = true;
        waitForRendering(window.page);
        wait(100);
        capture(window.page, data.tag);
        if (data.size !== "wide") {
            const scroll = findChild(window.page, "lockLoginOptions");
            scroll.contentItem.contentY = scroll.contentItem.contentHeight - scroll.height;
            waitForRendering(window.page);
            capture(window.page, data.tag + "-scrolled");
        }
    }
    function test_typography_data() { return [{tag:"light"}, {tag:"dark"}]; }
    function test_typography(data) {
        ShellTheme.previewMode = data.tag;
        const window = createTemporaryObject(harness, testCase, {width: 423, height: 700});
        window.page.visible = false;
        const card = createTemporaryObject(typography, window.contentItem,
            {configuration: window.configuration, width: 391, x: 16, y: 16});
        verify(card !== null);
        waitForRendering(card);
        capture(card, "typography-" + data.tag);
    }
    function test_idle_data() {
        const rows = [];
        for (const theme of ["light", "dark"])
            for (const state of ["off", "on", "error"])
                rows.push({tag: theme + "-" + state, theme, state});
        return rows;
    }
    function test_idle(data) {
        ShellTheme.previewMode = data.theme;
        const window = createTemporaryObject(harness, testCase, {width: 423, height: 1000});
        window.page.visible = false;
        if (data.state !== "off") {
            window.configuration.idleLockSettings = {version: 1, enabled: true, timeoutMinutes: 10, lockBeforeSleep: true};
            window.idleRuntime.runtimeStatus = "running";
            window.idleRuntime.statusText = "Hypridle is running with the saved timeout and lock-before-sleep request. Lock acquisition and the finite sleep inhibitor are not independently confirmed.";
        }
        if (data.state === "error") {
            window.idleRuntime.runtimeStatus = "external-owner";
            window.idleRuntime.statusText = "Another idle/screensaver service is running. Disable it yourself before retrying; HyprShelld does not replace it.";
        }
        const card = createTemporaryObject(idleCard, window.contentItem,
            {configuration: window.configuration, runtime: window.idleRuntime, width: 391, x: 16, y: 16});
        verify(card !== null);
        waitForRendering(card);
        capture(card, "idle-" + data.tag);
        card.LayoutMirroring.enabled = true;
        card.LayoutMirroring.childrenInherit = true;
        waitForRendering(card);
        capture(card, "idle-" + data.tag + "-rtl");
    }
    function test_login_data() {
        const rows = [];
        for (const theme of ["light", "dark"])
            for (const state of ["missing", "manual", "automatic"])
                rows.push({tag: theme + "-" + state, theme, state});
        return rows;
    }
    function test_login(data) {
        ShellTheme.previewMode = data.theme;
        const window = createTemporaryObject(harness, testCase, {width: 423, height: 1200});
        window.page.visible = false;
        const runtime = window.loginRuntime;
        if (data.state !== "missing") {
            runtime.available = true;
            runtime.callerEnrolled = true;
            runtime.enrolledUid = "1000";
            runtime.mode = data.state;
            runtime.publicationStatus = data.state === "automatic" ? "error" : "pending";
            if (data.state === "automatic") runtime.publicationError = "A saved wallpaper could not be prepared; the published appearance is unchanged.";
        }
        const card = createTemporaryObject(loginCard, window.contentItem,
            {runtime, width: 391, x: 16, y: 16});
        verify(card !== null);
        waitForRendering(card);
        capture(card, "publication-" + data.tag);
        card.LayoutMirroring.enabled = true;
        card.LayoutMirroring.childrenInherit = true;
        waitForRendering(card);
        capture(card, "publication-" + data.tag + "-rtl");
        if (data.state === "manual") {
            window.height = 480;
            card.confirm("enable");
            const dialog = findChild(card, "loginConfirmation");
            tryCompare(dialog, "opened", true);
            waitForRendering(dialog.contentItem);
            capture(dialog.contentItem, "login-confirm-content-" + data.theme);
            capture(dialog.footer, "login-confirm-actions-" + data.theme);
            dialog.close();
        }
    }
    function test_published_data() {
        const rows = [];
        for (const theme of ["light", "dark"])
            for (const direction of ["ltr", "rtl"])
                for (const size of ["wide", "compact"])
                    rows.push({tag: theme + "-" + direction + "-" + size, theme, direction,
                        width: size === "wide" ? 780 : 423, height: size === "wide" ? 900 : 480});
        return rows;
    }
    function test_published(data) {
        ShellTheme.previewMode = data.theme;
        const window = createTemporaryObject(harness, testCase, {width: data.width, height: data.height});
        const runtime = window.loginRuntime;
        runtime.available = true;
        runtime.publishedAppearance = {
            layout: LockLayout.defaults(), time: {hourCycle: "24h", locale: data.direction === "rtl" ? "ar-EG" : "en-US", leadingZero: false, showPeriod: true, showSeconds: true},
            fontFamily: "Manrope", iconTheme: "", borderEnabled: true, borderWidth: 3, cornerRadius: 15,
            effectiveMode: data.theme, configRevision: "33",
            wallpaperSource: Qt.resolvedUrl("../../data/wallpaper/backgrounds/quiet-peaks-" + data.theme + ".png"), wallpaperFit: "cover",
            palette: data.theme === "dark"
                ? {canvas: "#18242a", card: "#24363b", onSurface: "#efffff", primary: "#00d4c1", outline: "#58b2b2"}
                : {canvas: "#f3f9fa", card: "#e5f3f4", onSurface: "#142a2d", primary: "#006d65", outline: "#518481"}
        };
        runtime.published = true;
        runtime.publishedAt = "2026-09-14T12:00:00Z";
        window.page.previewMode = "published";
        window.page.LayoutMirroring.enabled = data.direction === "rtl";
        window.page.LayoutMirroring.childrenInherit = true;
        waitForRendering(window.page);
        wait(200);
        const preview = findChild(window.page, "lockLoginPreview");
        const wallpaper = findChild(preview, "lockPreviewWallpaper");
        tryCompare(wallpaper, "status", Image.Ready);
        compare(preview.publicPreview, true);
        compare(preview.editable, false);
        verify(preview.width <= window.page.width);
        const authentication = findChild(preview, "lockPreviewElement-authentication");
        compare(authentication.width - 2 * preview.borderWidth, 360);
        capture(window.page, "published-" + data.tag);
    }
    function cleanup() { ShellTime.preferenceProvider = null; ShellTheme.previewMode = ""; }
}
