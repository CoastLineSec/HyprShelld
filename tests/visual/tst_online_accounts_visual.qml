pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "OnlineAccountsVisual"
    when: windowShown
    Component {
        id: harness
        ApplicationWindow {
            width: 720; height: 900; visible: true
            property alias page: page
            property alias captureRoot: captureRoot
            color: ShellTheme.canvas
            palette.window: ShellTheme.canvas
            palette.windowText: ShellTheme.onSurface
            palette.base: ShellTheme.card
            palette.text: ShellTheme.onSurface
            palette.button: ShellTheme.floating
            palette.buttonText: ShellTheme.onSurface
            palette.highlight: ShellTheme.primary
            palette.highlightedText: ShellTheme.primaryForeground
            palette.placeholderText: ShellTheme.onSurfaceMuted
            palette.mid: ShellTheme.outline
            palette.dark: ShellTheme.outlineStrong
            palette.light: ShellTheme.floating
            palette.disabled.text: ShellTheme.onSurfaceDisabled
            palette.disabled.buttonText: ShellTheme.onSurfaceDisabled
            Item {
                id: captureRoot
                anchors.fill: parent
                Settings.OnlineAccountsPage {
                    id: page
                    anchors.fill: parent
                    serviceAvailable: true
                    storeReady: true
                }
                // Capture page and modal overlays together through a QML-owned
                // item. QtTest's root-item crop uses logical bounds on a
                // device-pixel framebuffer at fractional scale.
                Component.onCompleted: page.Overlay.overlay.parent = captureRoot
            }
        }
    }
    function service(properties = {}) {
        const value = {providerCapability: "unknown", implementation: "not-implemented", readiness: "not-applicable",
            authorization: "not-applicable", validation: "not-checked", lastValidated: "", connectionErrorCode: "",
            consumerEnabled: false, consumerState: "unavailable", syncHealth: "not-running", consumerErrorCode: ""};
        for (const key in properties) value[key] = properties[key];
        return value;
    }
    function identityServices(provider) {
        const calendar = provider === "nextcloud" || provider === "fastmail"
            ? service({providerCapability: "available", implementation: "implemented", readiness: "ready", authorization: "not-authorized"})
            : service({providerCapability: "available", readiness: "registration-unavailable"});
        const filesCapability = "available";
        return {calendar, email: service({providerCapability: "available", readiness: "registration-unavailable"}),
            files: service({providerCapability: filesCapability, readiness: "registration-unavailable"})};
    }
    function calendarServices(consumerState = "off") {
        return {calendar: service({providerCapability: "available", implementation: "implemented", readiness: "ready",
                authorization: "authorized", validation: "valid", lastValidated: "2026-09-20T16:30:00.000Z",
                consumerEnabled: consumerState === "active", consumerState,
                syncHealth: consumerState === "active" ? "unknown" : consumerState === "pause-unconfirmed" ? "degraded" : "not-running"}),
            email: service({providerCapability: "available"}), files: service({providerCapability: "conditional"})};
    }
    function test_capture_data() {
        const rows = [];
        for (const mode of ["light", "dark"])
            for (const state of ["empty", "accounts", "details", "services-overview", "add", "remove", "blocked", "google-add", "google-unavailable", "google-details",
                "microsoft-add", "microsoft-unavailable", "microsoft-details", "microsoft-policy",
                "fastmail-add", "fastmail-unavailable", "fastmail-details", "fastmail-renewal", "choose", "choose-compact",
                "icloud-add", "yahoo-add", "caldav-add", "calendar-details", "calendar-working", "calendar-unavailable", "fastmail-calendar",
                "sharing-disclosure", "sharing-pause", "sharing-unconfirmed", "sharing-backend", "sharing-storage", "sharing-active"])
                for (const rtl of [false, true])
                    rows.push({tag: mode + "-" + state + (rtl ? "-rtl" : "-ltr"), mode, state, rtl});
        return rows;
    }
    function test_capture(data) {
        ShellTheme.previewMode = data.mode;
        const window = createTemporaryObject(harness, testCase, {
            width: data.state === "empty" || data.state === "accounts" || data.state === "choose" || data.state === "services-overview" ? 720 : 423,
            height: data.state === "empty" || data.state === "accounts" || data.state === "choose" || data.state === "services-overview" ? 900 : 480
        });
        verify(window !== null);
        window.page.LayoutMirroring.enabled = data.rtl;
        window.page.LayoutMirroring.childrenInherit = true;
        window.page.caldavAvailable = true;
        window.page.calendarSharingAvailable = true;
        if (data.state !== "empty") window.page.accounts = [{
            id: "example", provider: "nextcloud", identity: data.rtl ? "مستخدم-تجريبي" : "sample-user",
            displayName: data.rtl ? "حساب تجريبي" : "Sample User", server: "https://cloud.example.com/nextcloud",
            status: "saved", lastChecked: "2026-09-15T16:30:00.000Z", busy: false, removalPending: false,
            services: identityServices("nextcloud")
        }];
        if (data.state === "accounts" || data.state === "google-details") {
            const google = {id: "google", provider: "google", identity: "123456789012345678901",
                displayName: "sample@example.invalid", emailVerified: true, server: "https://accounts.google.com",
                status: "saved", lastChecked: "2026-09-15T16:30:00.000Z", busy: false, removalPending: false,
                services: identityServices("google")};
            window.page.accounts = data.state === "accounts" ? [window.page.accounts[0], google] : [google];
        }
        if (data.state === "accounts" || data.state === "microsoft-details" || data.state === "microsoft-policy") {
            const microsoft = {id: "microsoft", provider: "microsoft", identity: "pairwise-subject-123",
                displayName: data.rtl ? "حساب تجريبي" : "sample@example.invalid", emailVerified: false,
                server: "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0",
                status: "saved", lastChecked: "2026-09-15T16:30:00.000Z", busy: false, removalPending: false};
            microsoft.services = identityServices("microsoft");
            window.page.accounts = data.state === "accounts" ? window.page.accounts.concat([microsoft]) : [microsoft];
        }
        if (data.state === "accounts" || data.state === "fastmail-details" || data.state === "fastmail-renewal") {
            const fastmail = {id: "fastmail", provider: "fastmail", identity: "u123_456-abc",
                displayName: data.rtl ? "حساب تجريبي" : "sample@example.invalid", emailVerified: false,
                server: "https://api.fastmail.com", status: data.state === "fastmail-renewal" ? "reconnect-required" : "saved",
                lastChecked: "2026-09-15T16:30:00.000Z", busy: false, removalPending: false,
                services: identityServices("fastmail")};
            window.page.accounts = data.state === "accounts" ? window.page.accounts.concat([fastmail]) : [fastmail];
        }
        if (data.state === "calendar-details" || data.state.indexOf("sharing-") === 0) window.page.accounts = [{
            id: "calendar", provider: "icloud", identity: "sample@example.invalid", displayName: data.rtl ? "التقويم الشخصي" : "Personal calendar",
            server: "https://caldav.icloud.com", status: "saved", busy: false, removalPending: false, calendarOnly: true,
            calendarSharing: {enabled: data.state === "sharing-active" || data.state === "sharing-pause", status: data.state === "sharing-unconfirmed"
                ? "pause-unconfirmed" : data.state === "sharing-backend" ? "backend-unavailable"
                : data.state === "sharing-active" || data.state === "sharing-pause" ? "active" : "off", errorCode: ""},
            calendarStatus: "connected", calendar: {lastChecked: "2026-09-20T16:30:00.000Z", calendars: [
                {url: "https://calendar.example.test/personal/", displayName: data.rtl ? "شخصي" : "Personal"},
                {url: "https://calendar.example.test/family/", displayName: data.rtl ? "العائلة" : "Family"}]},
            services: calendarServices(data.state === "sharing-unconfirmed" ? "pause-unconfirmed"
                : data.state === "sharing-active" || data.state === "sharing-pause" ? "active" : "off")
        }];
        if (data.state === "sharing-storage") {
            window.page.calendarSharingAvailable = false;
            const original = window.page.accounts[0];
            const stored = Object.assign({}, original, {
                calendarSharing: {enabled: true, status: "unavailable", errorCode: "storage-error"},
                services: Object.assign({}, original.services, {
                    calendar: service({providerCapability: "available", implementation: "implemented",
                        readiness: "ready", authorization: "authorized", validation: "blocked",
                        connectionErrorCode: "storage-error", consumerEnabled: true, consumerState: "unavailable",
                        syncHealth: "blocked", consumerErrorCode: "storage-error"})
                })
            });
            window.page.accounts = [stored];
        }
        waitForRendering(window.page); wait(100);
        if (data.state === "details" || data.state === "google-details" || data.state === "microsoft-details" || data.state === "fastmail-details") {
            const scroll = findChild(window, "onlineAccountsScroll");
            scroll.contentItem.contentY = scroll.contentItem.contentHeight - scroll.availableHeight;
        } else if (data.state === "services-overview") {
            const scroll = findChild(window, "onlineAccountsScroll");
            const card = findChild(window, "onlineAccountsCalendars");
            scroll.contentItem.contentY = Math.max(0, card.mapToItem(scroll.contentItem.contentItem, 0, 0).y - 64);
        } else if (data.state === "add") {
            window.page.openAdd("");
            findChild(window, "onlineAccountsServerInput").text = "https://cloud.example.com/nextcloud";
            tryCompare(findChild(window, "onlineAccountsAddDialog"), "opened", true);
            findChild(window, "onlineAccountsAddDialog").reviewing = true;
        } else if (data.state === "google-add" || data.state === "google-unavailable") {
            window.page.googleAvailable = data.state === "google-add";
            window.page.openAdd("");
            findChild(window, "onlineAccountsProvider").currentIndex = 1;
            tryCompare(findChild(window, "onlineAccountsAddDialog"), "opened", true);
            findChild(window, "onlineAccountsAddDialog").reviewing = true;
        } else if (data.state === "microsoft-add" || data.state === "microsoft-unavailable") {
            window.page.microsoftAvailable = data.state === "microsoft-add";
            window.page.openAdd("");
            findChild(window, "onlineAccountsProvider").currentIndex = 2;
            tryCompare(findChild(window, "onlineAccountsAddDialog"), "opened", true);
            findChild(window, "onlineAccountsAddDialog").reviewing = true;
        } else if (data.state === "microsoft-policy") {
            window.page.errorText = "Microsoft or your organization blocked this sign-in. Review the provider's sign-in page or contact your administrator; HyprShelld cannot bypass account or device policies.";
        } else if (data.state === "fastmail-add" || data.state === "fastmail-unavailable") {
            window.page.fastmailAvailable = data.state === "fastmail-add";
            window.page.openAdd("");
            findChild(window, "onlineAccountsProvider").currentIndex = 3;
            tryCompare(findChild(window, "onlineAccountsAddDialog"), "opened", true);
            findChild(window, "onlineAccountsAddDialog").fastmailCalendar = false;
            findChild(window, "onlineAccountsAddDialog").reviewing = true;
        } else if (data.state === "choose" || data.state === "choose-compact") {
            window.page.openAdd("");
            tryCompare(findChild(window, "onlineAccountsAddDialog"), "opened", true);
        } else if (["icloud-add", "yahoo-add", "caldav-add", "calendar-unavailable", "fastmail-calendar"].indexOf(data.state) >= 0) {
            window.page.caldavAvailable = data.state !== "calendar-unavailable";
            window.page.openAdd("");
            const dialog = findChild(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
            findChild(window, "onlineAccountsProvider").currentIndex = data.state === "fastmail-calendar" ? 3 : data.state === "yahoo-add" ? 5 : data.state === "caldav-add" ? 6 : 4;
            dialog.reviewing = true;
            findChild(window, "onlineAccountsCalDavLogin").text = "sample@example.invalid";
            findChild(window, "onlineAccountsServerInput").text = "https://calendar.example.test/dav";
        } else if (data.state === "calendar-working") {
            window.page.operation = "connect-calendars"; window.page.busy = true;
        } else if (data.state === "sharing-disclosure" || data.state === "sharing-pause") {
            window.page.openSharing(data.state === "sharing-disclosure");
            tryCompare(findChild(window, "onlineAccountsSharingDialog"), "opened", true);
        } else if (data.state === "calendar-details" || data.state.indexOf("sharing-") === 0) {
            const scroll = findChild(window, "onlineAccountsScroll");
            const card = findChild(window, data.state === "calendar-details" ? "onlineAccountsCalendars" : "onlineAccountsSharingStatus");
            scroll.contentItem.contentY = card.mapToItem(scroll.contentItem.contentItem, 0, 0).y;
        } else if (data.state === "fastmail-renewal") {
            window.page.errorText = "Fastmail authorization renewal was interrupted or could not be confirmed. Reconnect this account to save a fresh credential; the previous refresh credential will not be reused.";
        } else if (data.state === "remove") {
            const dialog = findChild(window, "onlineAccountsRemoveDialog");
            dialog.accountId = "example";
            dialog.open(); tryCompare(dialog, "opened", true);
        } else if (data.state === "blocked") {
            window.page.errorText = "Your credential keyring is locked. Retry the action and unlock it when prompted.";
            window.page.accounts = [{id: "example", provider: "nextcloud", identity: "sample-user", displayName: "Sample User",
                server: "https://cloud.example.com/nextcloud", status: "vault-locked", lastChecked: "2026-09-15T16:30:00.000Z",
                busy: false, removalPending: false, services: identityServices("nextcloud")}];
        }
        wait(150);
        const path = "/tmp/hyprshelld-online-accounts-scale-"
            + Math.round(window.page.Screen.devicePixelRatio * 100) + "-" + data.tag + ".png";
        let complete = false;
        let saved = false;
        window.captureRoot.grabToImage(result => {
            saved = result.saveToFile(path);
            complete = true;
        }, Qt.size(window.width, window.height));
        tryVerify(() => complete, 5000);
        verify(saved, path);
    }
    function cleanup() { ShellTheme.previewMode = ""; }
}
