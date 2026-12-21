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
    function standardsServices(provider, connected = false) {
        const conditional = provider === "synology" || provider === "custom";
        const calendarImplemented = provider === "nextcloud";
        return {calendar: service({providerCapability: conditional ? "conditional" : "available",
                implementation: calendarImplemented ? "implemented" : "not-implemented",
                readiness: calendarImplemented ? "ready" : "not-applicable", authorization: "not-authorized",
                consumerState: calendarImplemented ? "off" : "unavailable"}),
            email: service({providerCapability: provider === "nextcloud" || conditional ? "conditional" : "available",
                implementation: "implemented", readiness: "ready",
                authorization: connected ? "authorized" : "not-authorized", validation: connected ? "valid" : "not-checked",
                lastValidated: connected ? "2026-09-27T16:30:00.000Z" : "", consumerState: "off"}),
            files: service({providerCapability: conditional ? "conditional" : "available",
                implementation: "implemented", readiness: "ready",
                authorization: connected ? "authorized" : "not-authorized", validation: connected ? "valid" : "not-checked",
                lastValidated: connected ? "2026-09-27T16:31:00.000Z" : "", consumerState: "off"})};
    }
    function standardsAccount(provider = "mailbox", connected = false, rtl = false) {
        const value = {id: "standards", provider,
            identity: "sample@example.invalid", displayName: rtl ? "حساب تجريبي" : "sample@example.invalid",
            server: provider === "nextcloud" ? "https://cloud.example.com/nextcloud" : "",
            status: "saved", lastChecked: "2026-09-27T16:30:00.000Z", busy: false, removalPending: false,
            services: standardsServices(provider, connected)};
        if (connected) {
            value.email = {incoming: {protocol: "imap", host: "imap.mailbox.org", port: 993,
                    security: "implicit-tls", loginName: "sample@example.invalid", authentication: "PLAIN"},
                outgoing: {protocol: "smtp", host: "smtp.mailbox.org", port: 465,
                    security: "implicit-tls", loginName: "sample@example.invalid", authentication: "LOGIN"},
                lastChecked: "2026-09-27T16:30:00.000Z"};
            value.files = {root: "https://dav.mailbox.org/servlet/webdav.infostore/Userstore/",
                loginName: "sample@example.invalid", displayName: rtl ? "ملفات الحساب" : "Account files",
                davCompliance: ["1", "3", "extended-mkcol"], methods: ["OPTIONS", "PROPFIND"],
                quotaAvailableBytes: "9007199254740993", quotaUsedBytes: "34359738368",
                lastChecked: "2026-09-27T16:31:00.000Z"};
        }
        return value;
    }
    function registeredAccount(provider, kind, rtl = false) {
        const identity = provider === "dropbox" ? "dbid:SyntheticAccountId0123456789012345"
            : provider === "fastmail" ? "u123_456-abc" : "provider-subject-123";
        const value = {id: "registered", provider, identity,
            displayName: rtl ? "حساب تجريبي" : "sample@example.invalid",
            server: provider === "dropbox" ? "https://api.dropboxapi.com" : provider === "fastmail"
                ? "https://api.fastmail.com" : provider === "google" ? "https://accounts.google.com"
                : "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0",
            status: "saved", lastChecked: "2026-09-27T16:30:00.000Z", busy: false, removalPending: false,
            services: {calendar: service({providerCapability: provider === "dropbox" ? "not-offered" : "available",
                    implementation: provider === "dropbox" ? "not-implemented" : "implemented",
                    readiness: provider === "dropbox" ? "not-applicable" : "ready",
                    authorization: provider === "dropbox" ? "not-applicable"
                        : kind === "calendar" ? "authorized" : "not-authorized",
                    validation: kind === "calendar" ? "valid" : "not-checked",
                    consumerState: provider === "dropbox" ? "unavailable" : "off"}),
                email: service({providerCapability: provider === "dropbox" ? "not-offered" : "available",
                    implementation: provider === "dropbox" ? "not-implemented" : "implemented",
                    readiness: provider === "dropbox" ? "not-applicable" : "ready",
                    authorization: provider === "dropbox" ? "not-applicable"
                        : kind === "email" ? "authorized" : "not-authorized",
                    validation: kind === "email" ? "valid" : "not-checked", consumerState: "off"}),
                files: service({providerCapability: "available", implementation: "implemented",
                    readiness: "ready", authorization: kind === "files" ? "authorized" : "not-authorized",
                    validation: kind === "files" ? "valid" : "not-checked", consumerState: "off"})}};
        if (kind) {
            const adapters = {google: {calendar: "google-calendar-api", email: "gmail-api", files: "google-drive-api"},
                microsoft: {calendar: "microsoft-graph-calendar", email: "microsoft-graph-mail", files: "microsoft-graph-files"},
                fastmail: {email: "fastmail-jmap-mail"}, dropbox: {files: "dropbox-files-api"}};
            value[kind] = {connectionMethod: "provider-api", adapter: adapters[provider][kind],
                resourceId: provider === "dropbox" ? "5678" : "opaque-resource-123",
                displayName: rtl ? "ملفات الحساب" : kind === "files" ? "Provider Files" : "Provider " + kind,
                authorizedOperations: kind === "email" ? ["read", "send", "write"] : ["read", "write"],
                lastChecked: "2026-09-27T16:30:00.000Z"};
        }
        return value;
    }
    function protonAccount(kind = "email", rtl = false) {
        const linked = service({providerCapability: "available", implementation: "implemented", readiness: "ready",
            authorization: "authorized", validation: "valid", lastValidated: "2026-09-27T16:30:00.000Z", consumerState: "off"});
        const idle = service({providerCapability: "available", implementation: "implemented", readiness: "ready",
            authorization: "not-authorized", validation: "not-checked", consumerState: "off"});
        const rootUid = "ABCDEFGHIJKLMNOPQRSTUV~abcdefghijklmnopqrstuv";
        const value = {id: "proton", provider: "proton", server: "",
            identity: kind === "email" ? "sample@example.invalid" : rootUid,
            displayName: rtl ? "حساب بروتون" : kind === "email" ? "Proton Mail" : "Proton Drive",
            status: "saved", lastChecked: "2026-09-27T16:30:00.000Z", busy: false, removalPending: false,
            services: {calendar: service({providerCapability: "conditional", authorization: "not-authorized"}),
                email: kind === "email" ? linked : idle, files: kind === "files" ? linked : idle}};
        const common = {connectionMethod: "official-companion",
            adapter: kind === "email" ? "proton-mail-bridge" : "proton-drive-cli",
            companionId: kind === "email" ? "proton-mail-bridge" : "proton-drive-cli",
            version: kind === "email" ? "3.27.0" : "0.8.0", sessionOwnerUid: "1000",
            sessionSlot: kind === "email" ? "default" : "auth-session",
            credentialOwner: "external-companion",
            resourceId: kind === "email" ? "sample@example.invalid" : rootUid,
            displayName: kind === "email" ? "Proton Mail Bridge" : "Proton Drive",
            accountBinding: kind === "email" ? "verified-mailbox" : "identity-unavailable",
            lastChecked: "2026-09-27T16:30:00.000Z"};
        if (kind === "email") {
            common.incoming = {protocol: "imap", host: "127.0.0.1", port: 1143,
                security: "starttls-required", loginName: "sample@example.invalid", authentication: "password"};
            common.outgoing = {protocol: "smtp", host: "127.0.0.1", port: 1025,
                security: "starttls-required", loginName: "sample@example.invalid", authentication: "password"};
        }
        value[kind] = common;
        return value;
    }
    function iCloudDriveAccount(connected = false, readiness = "ready", rtl = false) {
        const linked = service({providerCapability: "conditional", implementation: "experimental",
            readiness: readiness, authorization: connected ? "authorized" : "not-authorized",
            validation: connected ? "valid" : "not-checked",
            lastValidated: connected ? "2026-09-27T16:32:00.000Z" : ""});
        const value = {id: "icloud-drive", provider: "icloud", server: "https://caldav.icloud.com",
            identity: "sample@example.invalid", displayName: rtl ? "حساب آي كلاود" : "Sample iCloud",
            status: "saved", lastChecked: "2026-09-27T16:30:00.000Z", busy: false,
            removalPending: false, calendarOnly: true,
            services: {calendar: service({providerCapability: "available", implementation: "implemented",
                    readiness: "ready", authorization: "authorized", validation: "valid",
                    lastValidated: "2026-09-27T16:30:00.000Z", consumerState: "off"}),
                email: service({providerCapability: "available", implementation: "implemented",
                    readiness: "ready", authorization: "not-authorized", validation: "not-checked"}),
                files: linked}};
        if (connected) value.files = {connectionMethod: "experimental-adapter",
            adapter: "rclone-icloud-drive", version: "1.75.1", resourceId: "a".repeat(64),
            displayName: "iCloud Drive", credentialOwner: "hyprshelld-secret-service",
            accountBinding: "apple-account-verified", retentionMode: "session-only",
            authorizedOperations: ["drive-service-validation"],
            lastChecked: "2026-09-27T16:32:00.000Z"};
        return value;
    }
    function test_capture_data() {
        const rows = [];
        for (const mode of ["light", "dark"])
            for (const state of ["empty", "accounts", "details", "services-overview", "add", "remove", "blocked", "google-add", "google-unavailable", "google-details",
                "microsoft-add", "microsoft-unavailable", "microsoft-details", "microsoft-policy",
                "fastmail-add", "fastmail-unavailable", "fastmail-details", "fastmail-renewal", "choose", "choose-compact",
                "icloud-add", "yahoo-add", "caldav-add", "calendar-details", "calendar-working", "calendar-unavailable", "fastmail-calendar",
                "sharing-disclosure", "sharing-pause", "sharing-unconfirmed", "sharing-backend", "sharing-storage", "sharing-active",
                "standards-overview", "standards-choose", "email-connect", "email-separate", "email-details",
                "files-connect", "files-nextcloud", "files-details", "service-disconnect",
                "notes-off", "notes-consent", "notes-disconnect",
                "v3-google-calendar", "v3-google-email", "v3-microsoft-files", "v3-fastmail-email",
                "v3-dropbox-details", "v3-calendar-no-sharing", "v3-google-consent", "v3-microsoft-consent",
                "v3-fastmail-consent", "v3-dropbox-choose", "v3-dropbox-review", "v3-dropbox-unavailable",
                "v3-dropbox-disconnect", "v4-proton-choose", "v4-proton-mail", "v4-proton-mail-unavailable",
                "v4-proton-drive", "v4-proton-drive-unavailable", "v4-proton-mail-details",
                "v4-proton-drive-details", "v4-proton-mail-disconnect", "v4-proton-disconnect",
                "v5-icloud-connect", "v5-icloud-challenge", "v5-icloud-adp", "v5-icloud-details",
                "v5-icloud-unavailable", "v5-icloud-disconnect"])
                for (const rtl of [false, true])
                    rows.push({tag: mode + "-" + state + (rtl ? "-rtl" : "-ltr"), mode, state, rtl});
        return rows;
    }
    function test_capture(data) {
        ShellTheme.previewMode = data.mode;
        const window = createTemporaryObject(harness, testCase, {
            width: data.state === "empty" || data.state === "accounts" || data.state === "choose" || data.state === "services-overview"
                || data.state === "standards-overview" || data.state === "standards-choose" ? 720 : 423,
            height: data.state === "empty" || data.state === "accounts" || data.state === "choose" || data.state === "services-overview"
                || data.state === "standards-overview" || data.state === "standards-choose" ? 900 : 480
        });
        verify(window !== null);
        window.page.LayoutMirroring.enabled = data.rtl;
        window.page.LayoutMirroring.childrenInherit = true;
        window.page.caldavAvailable = true;
        window.page.calendarSharingAvailable = true;
        const standardsState = ["standards-overview", "standards-choose", "email-connect", "email-separate", "email-details",
            "files-connect", "files-nextcloud", "files-details", "service-disconnect"].indexOf(data.state) >= 0;
        const companionState = data.state.indexOf("v4-proton-") === 0;
        const experimentalState = data.state.indexOf("v5-icloud-") === 0;
        window.page.serviceModelVersion = experimentalState ? 5 : companionState ? 4
            : data.state.indexOf("v3-") === 0 ? 3 : standardsState ? 2 : 1;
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
        if (standardsState && data.state !== "standards-choose") {
            const provider = data.state === "files-nextcloud" ? "nextcloud" : "mailbox";
            const connected = ["standards-overview", "email-details", "files-details", "service-disconnect"].indexOf(data.state) >= 0;
            window.page.accounts = [standardsAccount(provider, connected, data.rtl)];
        }
        if (data.state.indexOf("v3-") === 0) {
            const state = data.state;
            window.page.googleAvailable = true; window.page.microsoftAvailable = true;
            window.page.fastmailAvailable = true;
            window.page.dropboxAvailable = state !== "v3-dropbox-unavailable";
            window.page.calendarSharingAvailable = true;
            if (state.indexOf("v3-google") === 0 || state === "v3-calendar-no-sharing")
                window.page.accounts = [registeredAccount("google", state === "v3-google-email" ? "email" : "calendar", data.rtl)];
            else if (state.indexOf("v3-microsoft") === 0)
                window.page.accounts = [registeredAccount("microsoft", state === "v3-microsoft-files" ? "files" : "", data.rtl)];
            else if (state.indexOf("v3-fastmail") === 0)
                window.page.accounts = [registeredAccount("fastmail", state === "v3-fastmail-email" ? "email" : "", data.rtl)];
            else if (state === "v3-dropbox-details" || state === "v3-dropbox-disconnect")
                window.page.accounts = [registeredAccount("dropbox", "files", data.rtl)];
            else window.page.accounts = [];
        }
        if (companionState) {
            window.page.protonMailAvailable = data.state !== "v4-proton-mail-unavailable";
            window.page.protonDriveAvailable = data.state !== "v4-proton-drive-unavailable";
            if (data.state === "v4-proton-mail-details" || data.state === "v4-proton-mail-disconnect")
                window.page.accounts = [protonAccount("email", data.rtl)];
            else if (data.state === "v4-proton-drive-details" || data.state === "v4-proton-disconnect")
                window.page.accounts = [protonAccount("files", data.rtl)];
            else window.page.accounts = [];
        }
        if (experimentalState) {
            const connected = data.state === "v5-icloud-details"
                || data.state === "v5-icloud-disconnect";
            const readiness = data.state === "v5-icloud-unavailable"
                ? "dependency-unavailable" : "ready";
            window.page.icloudDriveAvailable = data.state !== "v5-icloud-unavailable";
            window.page.accounts = [iCloudDriveAccount(connected, readiness, data.rtl)];
        }
        const notesState = data.state.startsWith("notes-");
        if (notesState) {
            window.page.serviceModelVersion = 6;
            window.page.accounts = [standardsAccount("nextcloud", false, data.rtl)];
            window.page.notepaddEnabled = true;
            window.page.notesAccess = {enabled: data.state === "notes-disconnect", revision: "a".repeat(64)};
        }
        waitForRendering(window.page); wait(100);
        if (notesState) {
            const scroll = findChild(window, "onlineAccountsScroll");
            const card = findChild(window, "onlineAccountsNotes");
            scroll.contentItem.contentY = card.mapToItem(scroll.contentItem.contentItem, 0, 0).y - 24;
            if (data.state !== "notes-off") {
                findChild(window, "onlineAccountsNotesChange").clicked();
                tryCompare(findChild(window, "onlineAccountsNotesDialog"), "opened", true);
            }
        } else if (experimentalState) {
            if (data.state === "v5-icloud-details") {
                const scroll = findChild(window, "onlineAccountsScroll");
                const card = findChild(window, "onlineAccountsFilesService");
                scroll.contentItem.contentY = Math.max(0,
                    card.mapToItem(scroll.contentItem.contentItem, 0, 0).y - 48);
            } else if (data.state === "v5-icloud-disconnect") {
                window.page.requestServiceDisconnect("files");
                tryCompare(findChild(window, "onlineAccountsServiceDisconnectDialog"), "opened", true);
            } else {
                window.page.openFiles(window.page.accounts[0]);
                const dialog = findChild(window, "onlineAccountsICloudDriveDialog");
                tryCompare(dialog, "opened", true);
                if (data.state === "v5-icloud-connect") {
                    findChild(window, "onlineAccountsICloudDrivePrimaryPassword").text =
                        "synthetic-primary-password";
                    findChild(window, "onlineAccountsICloudDriveRetainPassword").checked = true;
                } else if (data.state === "v5-icloud-challenge") {
                    window.page.operation = "connect-icloud-files";
                    window.page.busy = true;
                    window.page.icloudDriveChallenge = "two-factor";
                    window.page.icloudDriveChallengeHint = "sms-available";
                    findChild(window, "onlineAccountsICloudDriveChallenge").text = "123456";
                } else if (data.state === "v5-icloud-adp") {
                    window.page.icloudDriveChallenge = "adp";
                    window.page.icloudDriveChallengeHint = "";
                }
            }
        } else if (companionState) {
            if (data.state === "v4-proton-choose" || data.state === "v4-proton-mail"
                    || data.state === "v4-proton-mail-unavailable" || data.state === "v4-proton-drive"
                    || data.state === "v4-proton-drive-unavailable") {
                window.page.openAdd("");
                const addDialog = findChild(window, "onlineAccountsAddDialog"); tryCompare(addDialog, "opened", true);
                const picker = findChild(window, "onlineAccountsProvider");
                picker.currentIndex = picker.providers.indexOf("proton");
                if (data.state.indexOf("drive") >= 0) addDialog.selectedKind = "files";
                if (data.state !== "v4-proton-choose") {
                    findChild(window, "onlineAccountsReview").clicked();
                    const protonDialog = findChild(window, "onlineAccountsProtonDialog");
                    tryCompare(protonDialog, "opened", true);
                    if (data.state.indexOf("mail") >= 0) {
                        findChild(window, "onlineAccountsProtonMailbox").text = "sample@example.invalid";
                        findChild(window, "onlineAccountsProtonBridgePassword").text = "synthetic-bridge-password";
                        findChild(window, "onlineAccountsProtonCertificate").text = "aa".repeat(32);
                    }
                }
            } else if (data.state === "v4-proton-disconnect" || data.state === "v4-proton-mail-disconnect") {
                window.page.requestServiceDisconnect(data.state === "v4-proton-mail-disconnect" ? "email" : "files");
                tryCompare(findChild(window, "onlineAccountsServiceDisconnectDialog"), "opened", true);
            } else {
                const scroll = findChild(window, "onlineAccountsScroll");
                const card = findChild(window, data.state === "v4-proton-mail-details"
                    ? "onlineAccountsEmailService" : "onlineAccountsFilesService");
                scroll.contentItem.contentY = Math.max(0, card.mapToItem(scroll.contentItem.contentItem, 0, 0).y - 48);
            }
        } else if (data.state.indexOf("v3-") === 0) {
            if (data.state === "v3-dropbox-choose" || data.state === "v3-dropbox-review"
                    || data.state === "v3-dropbox-unavailable") {
                window.page.openAdd("");
                const dialog = findChild(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
                const picker = findChild(window, "onlineAccountsProvider");
                picker.currentIndex = picker.providers.indexOf("dropbox");
                if (data.state !== "v3-dropbox-choose") dialog.reviewing = true;
            } else if (data.state.indexOf("-consent") >= 0) {
                window.page.openServiceAuthorization(data.state === "v3-dropbox-consent" ? "files"
                    : data.state === "v3-fastmail-consent" ? "email"
                    : data.state === "v3-microsoft-consent" ? "files" : "calendar");
                tryCompare(findChild(window, "onlineAccountsServiceAuthorizationDialog"), "opened", true);
            } else if (data.state === "v3-dropbox-disconnect") {
                window.page.requestServiceDisconnect("files");
                tryCompare(findChild(window, "onlineAccountsServiceDisconnectDialog"), "opened", true);
            } else {
                const scroll = findChild(window, "onlineAccountsScroll");
                const card = findChild(window, data.state === "v3-google-calendar" || data.state === "v3-calendar-no-sharing"
                    ? "onlineAccountsCalendars" : data.state.indexOf("-email") >= 0
                    ? "onlineAccountsEmailService" : "onlineAccountsFilesService");
                scroll.contentItem.contentY = Math.max(0, card.mapToItem(scroll.contentItem.contentItem, 0, 0).y - 36);
            }
        } else if (data.state === "standards-overview" || data.state === "email-details" || data.state === "files-details") {
            const scroll = findChild(window, "onlineAccountsScroll");
            const card = findChild(window, data.state === "files-details" ? "onlineAccountsFilesService" : "onlineAccountsEmailService");
            scroll.contentItem.contentY = Math.max(0, card.mapToItem(scroll.contentItem.contentItem, 0, 0).y - 48);
        } else if (data.state === "standards-choose") {
            window.page.openAdd("");
            tryCompare(findChild(window, "onlineAccountsAddDialog"), "opened", true);
        } else if (data.state === "email-connect" || data.state === "email-separate") {
            window.page.openEmail(window.page.accounts[0]);
            const dialog = findChild(window, "onlineAccountsMailDialog"); tryCompare(dialog, "opened", true);
            findChild(window, "onlineAccountsIncomingPassword").text = "synthetic-app-password";
            if (data.state === "email-separate") {
                findChild(window, "onlineAccountsSeparateOutgoing").checked = true;
                findChild(window, "onlineAccountsOutgoingLogin").text = "smtp-user@example.invalid";
                findChild(window, "onlineAccountsOutgoingPassword").text = "synthetic-smtp-password";
            }
        } else if (data.state === "files-connect" || data.state === "files-nextcloud") {
            window.page.openFiles(window.page.accounts[0]);
            const dialog = findChild(window, "onlineAccountsFilesDialog"); tryCompare(dialog, "opened", true);
            if (data.state === "files-connect") findChild(window, "onlineAccountsWebDavPassword").text = "synthetic-app-password";
        } else if (data.state === "service-disconnect") {
            window.page.requestServiceDisconnect("email");
            tryCompare(findChild(window, "onlineAccountsServiceDisconnectDialog"), "opened", true);
        } else if (data.state === "details" || data.state === "google-details" || data.state === "microsoft-details" || data.state === "fastmail-details") {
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
            findChild(window, "onlineAccountsAddDialog").selectedKind = "account";
            findChild(window, "onlineAccountsAddDialog").reviewing = true;
        } else if (data.state === "choose" || data.state === "choose-compact") {
            window.page.openAdd("");
            tryCompare(findChild(window, "onlineAccountsAddDialog"), "opened", true);
        } else if (["icloud-add", "yahoo-add", "caldav-add", "calendar-unavailable", "fastmail-calendar"].indexOf(data.state) >= 0) {
            window.page.caldavAvailable = data.state !== "calendar-unavailable";
            window.page.openAdd("");
            const dialog = findChild(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
            findChild(window, "onlineAccountsProvider").currentIndex = data.state === "fastmail-calendar" ? 3 : data.state === "yahoo-add" ? 5 : data.state === "caldav-add" ? 9 : 4;
            if (data.state === "fastmail-calendar") dialog.selectedKind = "calendar";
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
