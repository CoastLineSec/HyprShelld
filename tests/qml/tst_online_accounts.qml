pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "OnlineAccounts"
    when: windowShown
    QtObject {
        id: preferences
        property string timeHourCycle: "24h"
        property string timeLocale: "en-US"
        property bool timeLeadingZero: false
        property bool timeShowPeriod: true
        property bool timeShowSeconds: false
    }
    Component {
        id: providerIconHarness
        ApplicationWindow {
            width: 40; height: 40; visible: true
            property alias icon: icon
            property alias provider: icon.provider
            Settings.AccountProviderIcon { id: icon; anchors.fill: parent }
        }
    }
    Component {
        id: iCloudDriveDialogHarness
        ApplicationWindow {
            id: iCloudDriveWindow
            width: 423
            height: 480
            visible: true
            property alias dialog: iCloudDriveDialog
            property var connectArguments: []
            property string submittedChallenge: ""
            property int cancelCount: 0
            property int retryCount: 0
            Settings.AccountICloudDriveDialog {
                id: iCloudDriveDialog
                onConnectRequested: (appleId, primaryPassword, retainPassword) => {
                    iCloudDriveWindow.connectArguments = [appleId, primaryPassword, retainPassword];
                }
                onChallengeSubmitted: value => iCloudDriveWindow.submittedChallenge = value
                onCancelRequested: iCloudDriveWindow.cancelCount += 1
                onRetryRequested: iCloudDriveWindow.retryCount += 1
            }
        }
    }
    Component {
        id: harness
        ApplicationWindow {
            width: 423; height: 480; visible: true
            property alias page: page
            Settings.OnlineAccountsPage {
                id: page
                anchors.fill: parent
                serviceAvailable: true
                storeReady: true
                emaildComponentAvailable: true
                emaildComponentEnabled: true
            }
        }
    }
    SignalSpy { id: addSpy; signalName: "addRequested" }
    SignalSpy { id: googleAddSpy; signalName: "googleAddRequested" }
    SignalSpy { id: microsoftAddSpy; signalName: "microsoftAddRequested" }
    SignalSpy { id: fastmailAddSpy; signalName: "fastmailAddRequested" }
    SignalSpy { id: dropboxAddSpy; signalName: "dropboxAddRequested" }
    SignalSpy { id: protonMailConnectSpy; signalName: "protonMailConnectRequested" }
    SignalSpy { id: protonDriveConnectSpy; signalName: "protonDriveConnectRequested" }
    SignalSpy { id: icloudDriveConnectSpy; signalName: "icloudDriveConnectRequested" }
    SignalSpy { id: icloudDriveChallengeSpy; signalName: "icloudDriveChallengeSubmitted" }
    SignalSpy { id: icloudDrivePromptResetSpy; signalName: "icloudDrivePromptResetRequested" }
    SignalSpy { id: serviceAuthorizationSpy; signalName: "serviceAuthorizationRequested" }
    SignalSpy { id: checkSpy; signalName: "checkRequested" }
    SignalSpy { id: removeSpy; signalName: "removeRequested" }
    SignalSpy { id: cancelSpy; signalName: "cancelRequested" }
    SignalSpy { id: caldavAddSpy; signalName: "caldavAddRequested" }
    SignalSpy { id: calendarsConnectSpy; signalName: "calendarsConnectRequested" }
    SignalSpy { id: calendarsCheckSpy; signalName: "calendarsCheckRequested" }
    SignalSpy { id: calendarsDisconnectSpy; signalName: "calendarsDisconnectRequested" }
    SignalSpy { id: sharingSpy; signalName: "calendarSharingRequested" }
    SignalSpy { id: notesSpy; signalName: "notesAccessRequested" }
    SignalSpy { id: mailConnectSpy; signalName: "mailConnectRequested" }
    SignalSpy { id: emailCheckSpy; signalName: "emailCheckRequested" }
    SignalSpy { id: emailDisconnectSpy; signalName: "emailDisconnectRequested" }
    SignalSpy { id: emailConsumerStateSpy; signalName: "emailConsumerStateRequested" }
    SignalSpy { id: filesConnectSpy; signalName: "filesConnectRequested" }
    SignalSpy { id: filesCheckSpy; signalName: "filesCheckRequested" }
    SignalSpy { id: filesDisconnectSpy; signalName: "filesDisconnectRequested" }
    SignalSpy { id: iconPaintSpy; signalName: "painted" }
    function service(properties = {}) {
        const value = {providerCapability: "unknown", implementation: "not-implemented", readiness: "not-applicable",
            authorization: "not-applicable", validation: "not-checked", lastValidated: "", connectionErrorCode: "",
            consumerEnabled: false, consumerState: "unavailable", syncHealth: "not-running", consumerErrorCode: ""};
        for (const key in properties) value[key] = properties[key];
        return value;
    }
    function serviceSet(calendar, email, files) {
        return {calendar: calendar || service(), email: email || service(), files: files || service()};
    }
    function account(id = "one", status = "saved") {
        return {id: id, provider: "nextcloud", server: "https://cloud.example.test/nextcloud", identity: "sample-user", displayName: "Sample User", status: status,
            lastChecked: "2026-09-15T16:30:00.000Z", busy: false, removalPending: status === "removal-pending",
            services: serviceSet(
                service({providerCapability: "available", implementation: "implemented", readiness: "ready", authorization: "not-authorized"}),
                service({providerCapability: "conditional"}), service({providerCapability: "available"}))};
    }
    function googleAccount(id = "google", status = "saved") {
        return {id: id, provider: "google", server: "https://accounts.google.com", identity: "subject-123",
            displayName: "sample@example.invalid", emailVerified: true, status: status,
            lastChecked: "2026-09-15T16:30:00.000Z", busy: false, removalPending: status === "removal-pending",
            services: serviceSet(
                service({providerCapability: "available", readiness: "registration-unavailable"}),
                service({providerCapability: "available", readiness: "registration-unavailable"}),
                service({providerCapability: "available", readiness: "registration-unavailable"}))};
    }
    function microsoftAccount(id = "microsoft", status = "saved") {
        return {id: id, provider: "microsoft", server: "https://login.microsoftonline.com/9188040d-6c67-4c5b-b112-36a304b66dad/v2.0",
            identity: "pairwise-subject-123", displayName: "sample@example.invalid", emailVerified: false, status: status,
            lastChecked: "2026-09-15T16:30:00.000Z", busy: false, removalPending: status === "removal-pending",
            services: serviceSet(
                service({providerCapability: "available", readiness: "registration-unavailable"}),
                service({providerCapability: "available", readiness: "registration-unavailable"}),
                service({providerCapability: "available", readiness: "registration-unavailable"}))};
    }
    function fastmailAccount(id = "fastmail", status = "saved") {
        return {id: id, provider: "fastmail", server: "https://api.fastmail.com", identity: "u123_456-abc",
            displayName: "sample@example.invalid", emailVerified: false, status: status,
            lastChecked: "2026-09-15T16:30:00.000Z", busy: false, removalPending: status === "removal-pending",
            services: serviceSet(
                service({providerCapability: "available", implementation: "implemented", readiness: "ready", authorization: "not-authorized"}),
                service({providerCapability: "available"}), service({providerCapability: "available"}))};
    }
    function caldavAccount(provider = "icloud") {
        const emailCapability = provider === "caldav" ? "not-offered" : "available";
        const filesCapability = provider === "icloud" ? "conditional"
            : provider === "fastmail" ? "available" : "not-offered";
        const emailImplemented = provider !== "caldav";
        const filesImplemented = provider === "fastmail";
        return {id: "calendar", provider, server: "https://calendar.example.test/dav", identity: "sample@example.invalid",
            displayName: "Sample calendar", status: "saved", calendarOnly: true, busy: false, removalPending: false,
            calendarSharing: {enabled: false, status: "off", errorCode: ""},
            calendarStatus: "saved", calendar: {calendars: [{url: "https://calendar.example.test/dav/personal/", displayName: "Personal"}],
                lastChecked: "2026-09-20T16:30:00.000Z"},
            services: serviceSet(
                service({providerCapability: "available", implementation: "implemented", readiness: "ready", authorization: "authorized",
                    validation: "valid", lastValidated: "2026-09-20T16:30:00.000Z", consumerState: "off"}),
                service({providerCapability: emailCapability,
                    implementation: emailImplemented ? "implemented" : "not-implemented",
                    readiness: emailImplemented ? "ready" : "not-applicable",
                    authorization: emailImplemented ? "not-authorized" : "not-applicable", consumerState: "off"}),
                service({providerCapability: filesCapability,
                    implementation: filesImplemented ? "implemented" : provider === "icloud" ? "experimental" : "not-implemented",
                    readiness: filesImplemented ? "ready" : provider === "icloud" ? "dependency-unavailable" : "not-applicable",
                    authorization: filesCapability === "not-offered" ? "not-applicable" : "not-authorized", consumerState: "off"}))};
    }
    function standardsAccount(provider = "mailbox", connected = false) {
        const conditional = provider === "synology" || provider === "custom";
        const calendarImplemented = provider === "nextcloud";
        const calendarService = service({providerCapability: conditional ? "conditional" : "available",
            implementation: calendarImplemented ? "implemented" : "not-implemented",
            readiness: calendarImplemented ? "ready" : "not-applicable", authorization: "not-authorized",
            consumerState: calendarImplemented ? "off" : "unavailable"});
        const emailService = service({providerCapability: provider === "nextcloud" || conditional ? "conditional" : "available",
            implementation: "implemented", readiness: "ready",
            authorization: connected ? "authorized" : "not-authorized", validation: connected ? "valid" : "not-checked",
            lastValidated: connected ? "2026-09-27T16:30:00.000Z" : "", consumerState: "off"});
        const filesService = service({providerCapability: conditional ? "conditional" : "available",
            implementation: "implemented", readiness: "ready",
            authorization: connected ? "authorized" : "not-authorized", validation: connected ? "valid" : "not-checked",
            lastValidated: connected ? "2026-09-27T16:31:00.000Z" : "", consumerState: "off"});
        const value = {
            id: "standards", provider, server: provider === "nextcloud" ? "https://cloud.example.test/nextcloud" : "",
            identity: "sample@example.invalid", displayName: "sample@example.invalid", status: "saved",
            lastChecked: "2026-09-27T16:30:00.000Z", busy: false, removalPending: false,
            services: serviceSet(calendarService, emailService, filesService)
        };
        if (connected) {
            value.email = {
                incoming: {protocol: "imap", host: "imap.mailbox.org", port: 993, security: "implicit-tls",
                    loginName: "sample@example.invalid", authentication: "PLAIN"},
                outgoing: {protocol: "smtp", host: "smtp.mailbox.org", port: 465, security: "implicit-tls",
                    loginName: "sample@example.invalid", authentication: "LOGIN"},
                lastChecked: "2026-09-27T16:30:00.000Z"
            };
            value.files = {
                root: "https://dav.mailbox.org/servlet/webdav.infostore/Userstore/",
                loginName: "sample@example.invalid", displayName: "User store",
                davCompliance: ["1", "3"], methods: ["OPTIONS", "PROPFIND"],
                quotaAvailableBytes: "9007199254740993", quotaUsedBytes: "1024",
                lastChecked: "2026-09-27T16:31:00.000Z"
            };
        }
        return value;
    }
    function registeredAccount(provider, kind, connected = false) {
        const value = provider === "google" ? googleAccount("registered")
            : provider === "microsoft" ? microsoftAccount("registered")
            : provider === "fastmail" ? fastmailAccount("registered")
            : {id: "registered", provider: "dropbox", server: "https://api.dropboxapi.com",
                identity: "dbid:SyntheticAccountId0123456789012345", displayName: "Dropbox Sample",
                status: "saved", busy: false, removalPending: false, services: serviceSet()};
        value.services = serviceSet(
            service({providerCapability: provider === "dropbox" ? "not-offered" : "available",
                implementation: provider === "dropbox" ? "not-implemented" : "implemented",
                readiness: provider === "dropbox" ? "not-applicable" : "ready",
                authorization: provider === "dropbox" ? "not-applicable"
                    : kind === "calendar" && connected ? "authorized" : "not-authorized",
                validation: kind === "calendar" && connected ? "valid" : "not-checked",
                consumerState: provider === "dropbox" ? "unavailable" : "off"}),
            service({providerCapability: provider === "dropbox" ? "not-offered" : "available",
                implementation: provider === "dropbox" ? "not-implemented" : "implemented",
                readiness: provider === "dropbox" ? "not-applicable" : "ready",
                authorization: provider === "dropbox" ? "not-applicable"
                    : kind === "email" && connected ? "authorized" : "not-authorized",
                validation: kind === "email" && connected ? "valid" : "not-checked", consumerState: "off"}),
            service({providerCapability: "available",
                implementation: "implemented",
                readiness: "ready", authorization: kind === "files" && connected ? "authorized" : "not-authorized",
                validation: kind === "files" && connected ? "valid" : "not-checked", consumerState: "off"}));
        if (connected) {
            const adapters = {google: {calendar: "google-calendar-api", email: "gmail-api", files: "google-drive-api"},
                microsoft: {calendar: "microsoft-graph-calendar", email: "microsoft-graph-mail", files: "microsoft-graph-files"},
                fastmail: {email: "fastmail-jmap-mail"}, dropbox: {files: "dropbox-files-api"}};
            value[kind] = {connectionMethod: "provider-api", adapter: adapters[provider][kind],
                resourceId: provider === "dropbox" ? "5678" : "opaque-resource-123",
                displayName: kind === "files" ? "Provider Files" : "Provider " + kind,
                authorizedOperations: kind === "email" ? ["read", "send", "write"] : ["read", "write"],
                lastChecked: "2026-09-27T16:30:00.000Z"};
        }
        return value;
    }
    function emaildAccount(activationState = "off", backgroundEnabled = false) {
        const value = registeredAccount("google", "email", true);
        const retained = activationState === "off-retained";
        const hasBinding = activationState !== "off";
        const enabled = hasBinding && !retained;
        const active = activationState === "active";
        const email = value.services.email;
        email.consumerEnabled = enabled;
        email.consumerState = active ? "starting" : retained ? "off" : activationState;
        email.syncHealth = active ? "unknown" : "not-running";
        email.consumerProfileId = hasBinding ? "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa" : "";
        email.consumerAdapter = hasBinding ? "gmail-api" : "";
        email.consumerBindingReceipt = hasBinding ? "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb" : "";
        email.consumerGeneration = hasBinding ? "2" : "0";
        email.activationState = activationState;
        email.backgroundEnabled = active && backgroundEnabled;
        email.retainedProfile = retained;
        email.mailboxMetadataState = "not-requested";
        return value;
    }
    function protonAccount(kind = "email", connected = true) {
        const linked = service({providerCapability: "available", implementation: "implemented", readiness: "ready",
            authorization: connected ? "authorized" : "not-authorized", validation: connected ? "valid" : "not-checked",
            lastValidated: connected ? "2026-09-27T16:30:00.000Z" : "", consumerState: "off"});
        const idle = service({providerCapability: "available", implementation: "implemented", readiness: "ready",
            authorization: "not-authorized", validation: "not-checked", consumerState: "off"});
        const value = {id: "proton", provider: "proton", server: "",
            identity: kind === "email" ? "sample@example.invalid"
                : "ABCDEFGHIJKLMNOPQRSTUV~abcdefghijklmnopqrstuv",
            displayName: kind === "email" ? "Proton Mail" : "Proton Drive", status: "saved",
            lastChecked: "2026-09-27T16:30:00.000Z", busy: false, removalPending: false,
            services: serviceSet(service({providerCapability: "conditional", authorization: "not-authorized"}),
                kind === "email" ? linked : idle, kind === "files" ? linked : idle)};
        if (connected) {
            const common = {connectionMethod: "official-companion",
                adapter: kind === "email" ? "proton-mail-bridge" : "proton-drive-cli",
                companionId: kind === "email" ? "proton-mail-bridge" : "proton-drive-cli",
                version: kind === "email" ? "3.27.0" : "0.8.0", sessionOwnerUid: "1000",
                sessionSlot: kind === "email" ? "default" : "auth-session",
                credentialOwner: "external-companion",
                resourceId: kind === "email" ? "sample@example.invalid"
                    : "ABCDEFGHIJKLMNOPQRSTUV~abcdefghijklmnopqrstuv",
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
        }
        return value;
    }
    function iCloudDriveAccount(connected = false, readiness = "ready", retentionMode = "session-only") {
        const value = caldavAccount("icloud");
        value.id = "icloud";
        value.identity = "sample@example.invalid";
        value.displayName = "Sample iCloud";
        value.services.files = service({providerCapability: "conditional", implementation: "experimental",
            readiness: readiness, authorization: connected ? "authorized" : "not-authorized",
            validation: connected ? "valid" : "not-checked",
            lastValidated: connected ? "2026-09-27T16:32:00.000Z" : ""});
        if (connected) {
            value.files = {connectionMethod: "experimental-adapter", adapter: "rclone-icloud-drive",
                version: "1.75.1", resourceId: "a".repeat(64), displayName: "iCloud Drive",
                credentialOwner: "hyprshelld-secret-service", accountBinding: "apple-account-verified",
                retentionMode: retentionMode, authorizedOperations: ["drive-service-validation"],
                lastChecked: "2026-09-27T16:32:00.000Z"};
        }
        return value;
    }
    function make(properties = {}) {
        const window = createTemporaryObject(harness, testCase, properties);
        verify(window !== null);
        addSpy.target = window.page; googleAddSpy.target = window.page; microsoftAddSpy.target = window.page; checkSpy.target = window.page;
        removeSpy.target = window.page; cancelSpy.target = window.page; fastmailAddSpy.target = window.page;
        dropboxAddSpy.target = window.page; serviceAuthorizationSpy.target = window.page;
        protonMailConnectSpy.target = window.page; protonDriveConnectSpy.target = window.page;
        icloudDriveConnectSpy.target = window.page; icloudDriveChallengeSpy.target = window.page;
        icloudDrivePromptResetSpy.target = window.page;
        caldavAddSpy.target = window.page; calendarsConnectSpy.target = window.page; calendarsCheckSpy.target = window.page;
        calendarsDisconnectSpy.target = window.page;
        sharingSpy.target = window.page;
        notesSpy.target = window.page;
        mailConnectSpy.target = window.page; emailCheckSpy.target = window.page; emailDisconnectSpy.target = window.page;
        emailConsumerStateSpy.target = window.page;
        filesConnectSpy.target = window.page; filesCheckSpy.target = window.page; filesDisconnectSpy.target = window.page;
        waitForRendering(window.page);
        return window;
    }
    function control(window, name) {
        const item = findChild(window, name);
        verify(item !== null, name);
        verify(waitForPolish(window));
        return item;
    }
    function focusAndVerifyVisible(window, scroll, item) {
        item.forceActiveFocus();
        tryVerify(() => {
            if (!item.activeFocus) return false;
            const point = item.mapToItem(scroll.contentItem, 0, 0);
            return point.y >= -1 && point.y + item.height <= scroll.contentItem.height + 1;
        }, 1000, item.objectName + " must be fully visible while it has keyboard focus");
        verify(waitForPolish(window));
    }
    function clickPage(window, name) {
        const item = control(window, name);
        const scroll = control(window, "onlineAccountsScroll");
        const flick = scroll.contentItem;
        verify(waitForPolish(window));
        // Wrapped provider details can grow the scroll range after the first layout pass.
        tryVerify(() => {
            const y = item.mapToItem(flick.contentItem, 0, 0).y;
            flick.contentY = Math.max(0, Math.min(y - 18, flick.contentHeight - flick.height));
            const position = item.mapToItem(scroll, item.width / 2, item.height / 2);
            return position.y >= 0 && position.y < scroll.height;
        }, 1000, name + " must be inside the scroll viewport");
        mouseClick(item);
    }
    function reviewProvider(window, index = -1, accountOnly = false) {
        if (index >= 0) control(window, "onlineAccountsProvider").currentIndex = index;
        mouseClick(control(window, "onlineAccountsReview"));
        tryCompare(control(window, "onlineAccountsAddDialog"), "reviewing", true);
        if (control(window, "onlineAccountsAddDialog").fastmail)
            mouseClick(control(window, accountOnly ? "onlineAccountsFastmailAccountMode" : "onlineAccountsFastmailCalendarMode"));
    }
    function visualChild(item, name) {
        if (item.objectName === name) return item;
        for (const child of item.children || []) {
            const found = visualChild(child, name);
            if (found) return found;
        }
        return null;
    }
    function textChildContaining(item, needle) {
        if (item && item.text !== undefined && item.text.indexOf(needle) >= 0) return item;
        for (const child of item.children || []) {
            const found = textChildContaining(child, needle);
            if (found) return found;
        }
        return null;
    }
    function init() {
        ShellTime.preferenceProvider = preferences;
        preferences.timeHourCycle = "24h";
        ShellTheme.previewMode = "dark";
    }
    function cleanup() {
        addSpy.target = null; googleAddSpy.target = null; microsoftAddSpy.target = null; checkSpy.target = null; removeSpy.target = null; cancelSpy.target = null;
        addSpy.clear(); googleAddSpy.clear(); microsoftAddSpy.clear(); checkSpy.clear(); removeSpy.clear(); cancelSpy.clear();
        fastmailAddSpy.target = null; fastmailAddSpy.clear();
        dropboxAddSpy.target = null; dropboxAddSpy.clear();
        protonMailConnectSpy.target = null; protonMailConnectSpy.clear();
        protonDriveConnectSpy.target = null; protonDriveConnectSpy.clear();
        icloudDriveConnectSpy.target = null; icloudDriveConnectSpy.clear();
        icloudDriveChallengeSpy.target = null; icloudDriveChallengeSpy.clear();
        icloudDrivePromptResetSpy.target = null; icloudDrivePromptResetSpy.clear();
        serviceAuthorizationSpy.target = null; serviceAuthorizationSpy.clear();
        caldavAddSpy.target = null; caldavAddSpy.clear();
        calendarsConnectSpy.target = null; calendarsConnectSpy.clear();
        calendarsCheckSpy.target = null; calendarsCheckSpy.clear();
        calendarsDisconnectSpy.target = null; calendarsDisconnectSpy.clear();
        sharingSpy.target = null; sharingSpy.clear();
        notesSpy.target = null; notesSpy.clear();
        mailConnectSpy.target = null; mailConnectSpy.clear();
        emailCheckSpy.target = null; emailCheckSpy.clear();
        emailDisconnectSpy.target = null; emailDisconnectSpy.clear();
        emailConsumerStateSpy.target = null; emailConsumerStateSpy.clear();
        filesConnectSpy.target = null; filesConnectSpy.clear();
        filesCheckSpy.target = null; filesCheckSpy.clear();
        filesDisconnectSpy.target = null; filesDisconnectSpy.clear();
        iconPaintSpy.target = null; iconPaintSpy.clear();
        ShellTime.preferenceProvider = null;
        ShellTheme.previewMode = "";
    }
    function test_providerGraphics_data() {
        const rows = [];
        for (const provider of ["nextcloud", "google", "microsoft", "fastmail", "icloud", "yahoo", "mailbox", "synology", "custom", "caldav", "dropbox", "proton"])
            for (const mode of ["light", "dark"])
                for (const size of [32, 40])
                    rows.push({tag: provider + "-" + mode + "-" + size, provider, mode, size});
        return rows;
    }
    function test_providerGraphics(data) {
        ShellTheme.previewMode = data.mode;
        const window = createTemporaryObject(providerIconHarness, testCase, {
            provider: data.provider, width: data.size, height: data.size
        });
        verify(window !== null);
        const icon = window.icon;
        verify(waitForRendering(icon));
        const image = findChild(icon, "accountProviderImage");
        const calendar = findChild(icon, "accountProviderCalDav");
        const standards = findChild(icon, "accountProviderStandards");
        const dropbox = findChild(icon, "accountProviderDropbox");
        const proton = findChild(icon, "accountProviderProton");
        const fallback = findChild(icon, "accountProviderFallback");
        const tile = findChild(icon, "accountProviderTile");
        const artwork = findChild(icon, "accountProviderArtwork");
        compare(tile.width, data.size);
        compare(tile.height, data.size);
        compare(tile.radius, data.size / 4);
        compare(tile.color, icon.tileColor);
        compare(fallback.visible, false);
        compare(calendar.active, data.provider === "caldav");
        compare(standards.active, ["mailbox", "synology", "custom"].indexOf(data.provider) >= 0);
        compare(dropbox.active, data.provider === "dropbox");
        compare(proton.active, data.provider === "proton");
        compare(image.visible, false);
        compare(artwork.visible, ["caldav", "mailbox", "synology", "custom", "dropbox", "proton"].indexOf(data.provider) < 0);
        if (data.provider === "caldav") {
            tryCompare(calendar, "status", Loader.Ready);
            compare(calendar.item.color, ShellTheme.primaryContainer);
            compare(calendar.width * calendar.scale, data.size);
            compare(calendar.height * calendar.scale, data.size);
            verify(icon.logoSource.toString().length === 0);
        } else if (data.provider === "dropbox") {
            tryCompare(dropbox, "status", Loader.Ready);
            verify(dropbox.item !== null);
            verify(icon.logoSource.toString().length === 0);
        } else if (data.provider === "proton") {
            tryCompare(proton, "status", Loader.Ready);
            verify(proton.item !== null);
            verify(icon.logoSource.toString().length === 0);
        } else if (["mailbox", "synology", "custom"].indexOf(data.provider) >= 0) {
            tryCompare(standards, "status", Loader.Ready);
            verify(standards.item !== null);
            verify(icon.logoSource.toString().length === 0);
        } else {
            tryCompare(image, "status", Image.Ready);
            verify(image.sourceSize.width > 0 && image.sourceSize.height > 0);
            verify(Math.max(image.sourceSize.width, image.sourceSize.height) >= Math.ceil(data.size * icon.Screen.devicePixelRatio));
            if (data.provider === "nextcloud") verify(image.implicitWidth > image.implicitHeight * 1.9);
            tryVerify(() => artwork.isImageLoaded(icon.logoSource));
            iconPaintSpy.target = artwork;
            artwork.requestPaint();
            tryVerify(() => iconPaintSpy.count > 0);
            const ctx = artwork.getContext("2d");
            // Canvas image-data coordinates address the physical backing image.
            const pixels = ctx.getImageData(0, 0,
                Math.ceil(artwork.width * icon.Screen.devicePixelRatio),
                Math.ceil(artwork.height * icon.Screen.devicePixelRatio));
            compare(pixels.data[3], 0, "Artwork must not fill the rounded tile's top-left corner");
            compare(pixels.data[(pixels.width - 1) * 4 + 3], 0,
                "Artwork must not fill the rounded tile's top-right corner");
            compare(pixels.data[pixels.data.length - 1], 0,
                "Artwork must not fill the rounded tile's bottom-right corner");
            let hasMark = false;
            for (let i = 3; i < pixels.data.length; i += 4)
                if (pixels.data[i] > 0) { hasMark = true; break; }
            verify(hasMark, "Provider artwork must actually render, not only load");
        }
    }
    function test_providerGraphicsRemainSquare() {
        const window = createTemporaryObject(providerIconHarness, testCase, {provider: "microsoft", width: 60, height: 40});
        verify(window !== null);
        const tile = findChild(window.icon, "accountProviderTile");
        compare(tile.width, 40); compare(tile.height, 40);
        compare(tile.x, 10); compare(tile.y, 0); compare(tile.radius, 10);
        compare(tile.color, "#ffffff");
        compare(window.icon.logoInset, 0.2);
    }
    function test_providerGraphicsFollowThemeAndProviderChanges() {
        const window = createTemporaryObject(providerIconHarness, testCase, {provider: "caldav"});
        verify(window !== null);
        const icon = window.icon;
        verify(waitForRendering(icon));
        const calendar = findChild(icon, "accountProviderCalDav");
        tryCompare(calendar, "status", Loader.Ready);
        const darkColor = calendar.item.color.toString();
        ShellTheme.previewMode = "light";
        compare(calendar.item.color, ShellTheme.primaryContainer);
        verify(calendar.item.color.toString() !== darkColor);
        icon.provider = "yahoo";
        tryCompare(findChild(icon, "accountProviderImage"), "status", Image.Ready);
        compare(calendar.active, false);
        compare(calendar.item, null);
        icon.provider = "unknown-provider";
        compare(findChild(icon, "accountProviderFallback").visible, true);
        compare(findChild(icon, "accountProviderImage").visible, false);
        compare(findChild(icon, "accountProviderArtwork").visible, false);
    }
    function test_emptyStateHasOnlyImplementedProviderAndNoContentToggles() {
        const window = make();
        compare(window.page.selectedAccount, null);
        verify(control(window, "onlineAccountsAdd").enabled);
        compare(control(window, "onlineAccountsDetails").visible, false);
        const emptyState = control(window, "onlineAccountsEmptyState");
        verify(emptyState.text.indexOf("add Email and Files connections") >= 0);
        verify(emptyState.text.indexOf("starts automatically") >= 0);
        verify(emptyState.text.indexOf("not enabled here") < 0);
        clickPage(window, "onlineAccountsAdd");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        compare(dialog.title, "Add account");
        compare(control(window, "onlineAccountsProvider").currentText, "Nextcloud");
        reviewProvider(window);
        const disclosure = control(window, "onlineAccountsAccessDisclosure");
        verify(disclosure.text.indexOf("broader access") >= 0);
        verify(disclosure.text.indexOf("does not fetch calendars") >= 0);
        compare(addSpy.count, 0);
        mouseClick(control(window, "onlineAccountsAddCancel"));
        tryCompare(dialog, "opened", false); compare(addSpy.count, 0);
    }
    function test_fastmailMissingRegistrationAndCoreOnlySubmission() {
        const window = make(); window.page.openAdd("");
        const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        const picker = control(window, "onlineAccountsProvider"); tryVerify(() => picker.activeFocus);
        keyClick(Qt.Key_Down); keyClick(Qt.Key_Down); keyClick(Qt.Key_Down);
        compare(picker.currentText, "Fastmail");
        reviewProvider(window, -1, true);
        verify(control(window, "onlineAccountsFastmailUnavailable").visible);
        verify(!control(window, "onlineAccountsServerInput").visible);
        verify(!control(window, "onlineAccountsContinue").enabled);
        control(window, "onlineAccountsContinue").clicked(); compare(fastmailAddSpy.count, 0);
        window.page.fastmailAvailable = true;
        verify(!control(window, "onlineAccountsFastmailUnavailable").visible);
        const disclosure = control(window, "onlineAccountsAccessDisclosure").text;
        verify(disclosure.indexOf("urn:ietf:params:jmap:core") >= 0);
        verify(disclosure.indexOf("not mail, calendar or file") >= 0);
        verify(disclosure.indexOf("single personal account ID") >= 0);
        verify(disclosure.indexOf("not OIDC") >= 0);
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(fastmailAddSpy.count, 1); compare(fastmailAddSpy.signalArguments[0][0], "");
        compare(addSpy.count, 0); compare(googleAddSpy.count, 0); compare(microsoftAddSpy.count, 0);
    }
    function test_fastmailReconnectAndUnavailableFocus() {
        const window = make(); window.page.accounts = [fastmailAccount()];
        window.page.openAdd("fastmail");
        const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        compare(dialog.title, "Reconnect Fastmail");
        verify(!control(window, "onlineAccountsProvider").visible);
        tryVerify(() => control(window, "onlineAccountsAddCancel").activeFocus);
        keyClick(Qt.Key_Escape); tryCompare(dialog, "opened", false); compare(fastmailAddSpy.count, 0);
        window.page.fastmailAvailable = true; window.page.openAdd("fastmail"); tryCompare(dialog, "opened", true);
        tryVerify(() => control(window, "onlineAccountsContinue").activeFocus);
        keyClick(Qt.Key_Space); compare(fastmailAddSpy.count, 1); compare(fastmailAddSpy.signalArguments[0][0], "fastmail");
    }
    function test_fastmailAvailabilityAndRemovalGuards() {
        const window = make(); window.page.accounts = [fastmailAccount()]; window.page.fastmailAvailable = true;
        window.page.openAdd("fastmail"); const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true); window.page.fastmailAvailable = false;
        verify(!control(window, "onlineAccountsContinue").enabled);
        control(window, "onlineAccountsContinue").clicked(); compare(fastmailAddSpy.count, 0);
        window.page.accounts = [fastmailAccount("fastmail", "removal-pending")];
        tryCompare(dialog, "opened", false);
        verify(!control(window, "onlineAccountsCheck").enabled); verify(!control(window, "onlineAccountsReconnect").enabled);
        verify(control(window, "onlineAccountsRemove").enabled);
        window.page.openAdd("fastmail"); verify(!dialog.opened);
        clickPage(window, "onlineAccountsRemove"); const remove = control(window, "onlineAccountsRemoveDialog");
        tryCompare(remove, "opened", true); mouseClick(control(window, "onlineAccountsRemoveConfirm"));
        compare(removeSpy.signalArguments[0][0], "fastmail");
    }
    function test_fastmailDetailsDescribeSessionNotVerifiedEmail() {
        const window = make(); window.page.accounts = [fastmailAccount("fastmail", "reconnect-required")];
        verify(!control(window, "onlineAccountsEmail").visible);
        verify(control(window, "onlineAccountsIdentity").text.indexOf("personal account ID") >= 0);
        const meaning = control(window, "onlineAccountsValidationMeaning").text;
        verify(meaning.indexOf("not an OIDC identity") >= 0); verify(meaning.indexOf("requires Reconnect") >= 0);
        verify(control(window, "onlineAccountsAccessManagement").text.indexOf("Fastmail") >= 0);
        clickPage(window, "onlineAccountsCheck"); compare(checkSpy.signalArguments[0][0], "fastmail");
    }
    function test_freshFailureAndOperationRevealButNormalUpdatesPreserveScroll() {
        const window = make(); window.page.accounts = [account()];
        const scroll = control(window, "onlineAccountsScroll"); const flick = scroll.contentItem;
        wait(30); flick.contentY = flick.contentHeight - flick.height; wait(30);
        verify(flick.contentY > 0); const before = flick.contentY;
        window.page.googleAvailable = true; wait(30); compare(flick.contentY, before);
        window.page.errorText = "Your credential keyring is locked. Retry and unlock when prompted.";
        tryCompare(flick, "contentY", 0);
        const error = control(window, "onlineAccountsError");
        verify(error.mapToItem(scroll, 0, 0).y >= 0);
        flick.contentY = flick.contentHeight - flick.height; wait(30); const errorPosition = flick.contentY;
        window.page.errorText = ""; wait(30); verify(flick.contentY > 0);
        window.page.operation = "check"; window.page.busy = true; tryCompare(flick, "contentY", 0);
        verify(control(window, "onlineAccountsCancelOperation").mapToItem(scroll, 0, 0).y >= 0);
        verify(errorPosition > 0);
    }
    function test_compactKeyboardActionsStayInViewport_data() {
        return [{tag: "ltr", rtl: false}, {tag: "rtl", rtl: true}];
    }
    function test_compactKeyboardActionsStayInViewport(data) {
        const window = make(); window.page.accounts = [account()];
        window.page.LayoutMirroring.enabled = data.rtl; window.page.LayoutMirroring.childrenInherit = true;
        const scroll = control(window, "onlineAccountsScroll");
        control(window, "onlineAccountsAdd").forceActiveFocus(); wait(30);
        for (const name of ["onlineAccountsCheck", "onlineAccountsReconnect", "onlineAccountsRemove"]) {
            keyClick(Qt.Key_Tab); const target = control(window, name);
            tryVerify(() => target.activeFocus);
            tryVerify(() => { const p = target.mapToItem(scroll, 0, 0); return p.y >= 0 && p.y + target.height <= scroll.height; });
        }
    }
    function test_addSubmitsOnlyServerAndNoSecret() {
        const window = make();
        clickPage(window, "onlineAccountsAdd");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        reviewProvider(window);
        control(window, "onlineAccountsServerInput").text = " https://cloud.example.test/nextcloud ";
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(addSpy.count, 1);
        compare(addSpy.signalArguments[0][0], "https://cloud.example.test/nextcloud");
        compare(addSpy.signalArguments[0][1], "");
        tryCompare(dialog, "opened", false);
    }
    function test_googleMissingRegistrationExplainsUnavailableAndDoesNotSubmit() {
        const window = make();
        clickPage(window, "onlineAccountsAdd");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        reviewProvider(window, 1);
        verify(control(window, "onlineAccountsGoogleUnavailable").visible);
        verify(control(window, "onlineAccountsGoogleUnavailable").text.indexOf("registration") >= 0);
        verify(!control(window, "onlineAccountsServerInput").visible);
        verify(!control(window, "onlineAccountsContinue").enabled);
        control(window, "onlineAccountsContinue").clicked();
        compare(googleAddSpy.count, 0); compare(addSpy.count, 0);
        control(window, "onlineAccountsProvider").currentIndex = 0;
        control(window, "onlineAccountsServerInput").text = "https://cloud.example.test";
        verify(control(window, "onlineAccountsContinue").enabled);
    }
    function test_googleIdentityOnlyDisclosureAndTypedSubmission() {
        const window = make(); window.page.googleAvailable = true;
        clickPage(window, "onlineAccountsAdd");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        const picker = control(window, "onlineAccountsProvider");
        tryVerify(() => picker.activeFocus);
        // Use the actual provider picker keyboard interaction.
        keyClick(Qt.Key_Down);
        compare(picker.currentIndex, 1);
        reviewProvider(window);
        verify(!control(window, "onlineAccountsGoogleUnavailable").visible);
        verify(!control(window, "onlineAccountsServerInput").visible);
        const disclosure = control(window, "onlineAccountsAccessDisclosure").text;
        verify(disclosure.indexOf("openid and email") >= 0);
        verify(disclosure.indexOf("does not request Calendar, Gmail or Drive") >= 0);
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(googleAddSpy.count, 1); compare(googleAddSpy.signalArguments[0][0], "");
        compare(addSpy.count, 0); tryCompare(dialog, "opened", false);
    }
    function test_googleReconnectKeepsProviderAndIdentity() {
        const window = make(); window.page.googleAvailable = true;
        window.page.accounts = [account(), googleAccount()];
        window.page.selectedAccountId = "google";
        clickPage(window, "onlineAccountsReconnect");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        compare(dialog.title, "Reconnect Google");
        verify(!control(window, "onlineAccountsProvider").visible);
        verify(!control(window, "onlineAccountsServerInput").visible);
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(googleAddSpy.count, 1); compare(googleAddSpy.signalArguments[0][0], "google");
        compare(addSpy.count, 0);
    }
    function test_googleAvailabilityLossBlocksOpenDialog() {
        const window = make(); window.page.googleAvailable = true;
        window.page.openAdd("");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        reviewProvider(window, 1);
        verify(control(window, "onlineAccountsContinue").enabled);
        window.page.googleAvailable = false;
        verify(!control(window, "onlineAccountsContinue").enabled);
        control(window, "onlineAccountsContinue").clicked(); compare(googleAddSpy.count, 0);
        window.page.visible = false;
        tryCompare(dialog, "opened", false);
    }
    function test_googleDetailsDistinguishSubjectFromEmailClaimAndRetainRemoval() {
        const window = make(); window.page.accounts = [googleAccount()];
        const email = control(window, "onlineAccountsEmail");
        verify(email.visible); verify(email.text.indexOf("verified by Google") >= 0);
        verify(control(window, "onlineAccountsIdentity").text.indexOf("subject-123") >= 0);
        verify(control(window, "onlineAccountsAccessManagement").text.indexOf("Google Account") >= 0);
        const row = googleAccount(); row.emailVerified = false;
        window.page.accounts = [row];
        verify(email.text.indexOf("reported by Google") >= 0);
        verify(email.text.indexOf("verified by Google") < 0);
        clickPage(window, "onlineAccountsCheck"); compare(checkSpy.signalArguments[0][0], "google");
        // Local removal still works when this build cannot sign in to Google.
        verify(!window.page.googleAvailable);
        clickPage(window, "onlineAccountsRemove");
        const dialog = control(window, "onlineAccountsRemoveDialog"); tryCompare(dialog, "opened", true);
        mouseClick(control(window, "onlineAccountsRemoveConfirm"));
        compare(removeSpy.signalArguments[0][0], "google");
    }
    function test_googlePendingRemovalCannotReconnect() {
        const window = make(); window.page.googleAvailable = true;
        window.page.accounts = [googleAccount("google", "removal-pending")];
        verify(!control(window, "onlineAccountsCheck").enabled);
        verify(!control(window, "onlineAccountsReconnect").enabled);
        verify(control(window, "onlineAccountsRemove").enabled);
        window.page.openAdd("google");
        verify(!control(window, "onlineAccountsAddDialog").opened);
    }
    function test_microsoftMissingRegistrationExplainsUnavailableAndDoesNotSubmit() {
        const window = make();
        clickPage(window, "onlineAccountsAdd");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        const picker = control(window, "onlineAccountsProvider");
        tryVerify(() => picker.activeFocus);
        keyClick(Qt.Key_Down); keyClick(Qt.Key_Down);
        compare(picker.currentText, "Microsoft");
        reviewProvider(window);
        verify(control(window, "onlineAccountsMicrosoftUnavailable").visible);
        verify(control(window, "onlineAccountsMicrosoftUnavailable").text.indexOf("registration") >= 0);
        verify(!control(window, "onlineAccountsGoogleUnavailable").visible);
        verify(!control(window, "onlineAccountsServerInput").visible);
        verify(!control(window, "onlineAccountsContinue").enabled);
        control(window, "onlineAccountsContinue").clicked();
        compare(microsoftAddSpy.count, 0); compare(googleAddSpy.count, 0); compare(addSpy.count, 0);
        picker.currentIndex = 0;
        control(window, "onlineAccountsServerInput").text = "https://cloud.example.test";
        verify(control(window, "onlineAccountsContinue").enabled);
    }
    function test_microsoftIdentityOnlyDisclosureAndTypedSubmission() {
        const window = make(); window.page.microsoftAvailable = true;
        clickPage(window, "onlineAccountsAdd");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        reviewProvider(window, 2);
        verify(!control(window, "onlineAccountsMicrosoftUnavailable").visible);
        verify(!control(window, "onlineAccountsServerInput").visible);
        const disclosure = control(window, "onlineAccountsAccessDisclosure").text;
        verify(disclosure.indexOf("personal Microsoft account") >= 0);
        verify(disclosure.indexOf("work or school") >= 0);
        verify(disclosure.indexOf("openid, profile and email") >= 0);
        verify(disclosure.indexOf("offline_access") >= 0);
        verify(disclosure.indexOf("does not request Calendar, Mail or Drive") >= 0);
        verify(disclosure.indexOf("policies may prevent sign-in") >= 0);
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(microsoftAddSpy.count, 1); compare(microsoftAddSpy.signalArguments[0][0], "");
        compare(googleAddSpy.count, 0); compare(addSpy.count, 0);
        tryCompare(dialog, "opened", false);
    }
    function test_microsoftReconnectPreservesAccountAndProvider() {
        const window = make(); window.page.microsoftAvailable = true;
        window.page.accounts = [account(), googleAccount(), microsoftAccount()];
        window.page.selectedAccountId = "microsoft";
        clickPage(window, "onlineAccountsReconnect");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        compare(dialog.title, "Reconnect Microsoft");
        verify(!control(window, "onlineAccountsProvider").visible);
        verify(!control(window, "onlineAccountsServerInput").visible);
        tryVerify(() => control(window, "onlineAccountsContinue").activeFocus);
        keyClick(Qt.Key_Space);
        compare(microsoftAddSpy.count, 1); compare(microsoftAddSpy.signalArguments[0][0], "microsoft");
        compare(googleAddSpy.count, 0); compare(addSpy.count, 0);
    }
    function test_microsoftUnavailableReconnectFocusesCancelAndEscapeDoesNotSubmit() {
        const window = make(); window.page.accounts = [microsoftAccount()];
        window.page.openAdd("microsoft");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        tryVerify(() => control(window, "onlineAccountsAddCancel").activeFocus);
        verify(!control(window, "onlineAccountsContinue").enabled);
        keyClick(Qt.Key_Escape); tryCompare(dialog, "opened", false);
        compare(microsoftAddSpy.count, 0);
    }
    function test_microsoftAvailabilityLossPreventsSubmissionAndAccountLossClosesReconnect() {
        const window = make(); window.page.microsoftAvailable = true;
        window.page.accounts = [microsoftAccount()]; window.page.openAdd("microsoft");
        const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        verify(control(window, "onlineAccountsContinue").enabled);
        window.page.microsoftAvailable = false;
        verify(!control(window, "onlineAccountsContinue").enabled);
        control(window, "onlineAccountsContinue").clicked(); compare(microsoftAddSpy.count, 0);
        window.page.accounts = []; tryCompare(dialog, "opened", false);
    }
    function test_microsoftDetailsNeverClaimVerifiedEmailAndKeepLocalRemoval() {
        const window = make(); window.page.accounts = [microsoftAccount()];
        const label = control(window, "onlineAccountsEmail");
        verify(label.visible); verify(label.text.indexOf("reported by Microsoft") >= 0);
        verify(label.text.indexOf("verified") < 0);
        verify(control(window, "onlineAccountsIdentity").text.indexOf("pairwise-subject-123") >= 0);
        verify(control(window, "onlineAccountsAccessManagement").text.indexOf("administrator") >= 0);
        const row = microsoftAccount(); row.displayName = ""; window.page.accounts = [row];
        verify(label.text.indexOf("did not provide") >= 0);
        clickPage(window, "onlineAccountsCheck"); compare(checkSpy.signalArguments[0][0], "microsoft");
        verify(!window.page.microsoftAvailable);
        clickPage(window, "onlineAccountsRemove");
        const dialog = control(window, "onlineAccountsRemoveDialog"); tryCompare(dialog, "opened", true);
        mouseClick(control(window, "onlineAccountsRemoveConfirm"));
        compare(removeSpy.signalArguments[0][0], "microsoft");
    }
    function test_microsoftPendingRemovalCannotCheckOrReconnect() {
        const window = make(); window.page.microsoftAvailable = true;
        window.page.accounts = [microsoftAccount("microsoft", "removal-pending")];
        verify(!control(window, "onlineAccountsCheck").enabled);
        verify(!control(window, "onlineAccountsReconnect").enabled);
        verify(control(window, "onlineAccountsRemove").enabled);
        window.page.openAdd("microsoft"); verify(!control(window, "onlineAccountsAddDialog").opened);
    }
    function test_reconnectIsBoundToSelectedAccountAndExistingServer() {
        const window = make();
        window.page.accounts = [account("one"), account("two", "reconnect-required")];
        window.page.selectedAccountId = "two";
        clickPage(window, "onlineAccountsReconnect");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        verify(control(window, "onlineAccountsServerInput").readOnly);
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(addSpy.count, 1);
        compare(addSpy.signalArguments[0][1], "two");
        compare(addSpy.signalArguments[0][0], window.page.accounts[1].server);
    }
    function test_removeDefaultsToCancelAndEscapeDoesNotSubmit() {
        const window = make();
        window.page.accounts = [account()];
        clickPage(window, "onlineAccountsRemove");
        const dialog = control(window, "onlineAccountsRemoveDialog");
        tryCompare(dialog, "opened", true);
        const cancel = control(window, "onlineAccountsRemoveCancel");
        tryVerify(() => cancel.activeFocus);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "opened", false);
        compare(removeSpy.count, 0);
        clickPage(window, "onlineAccountsRemove");
        tryCompare(dialog, "opened", true);
        mouseClick(control(window, "onlineAccountsRemoveConfirm"));
        compare(removeSpy.count, 1);
        compare(removeSpy.signalArguments[0][0], "one");
        tryCompare(dialog, "opened", false);
    }
    function test_removalConfirmationClosesOnAccountLossOrUnavailableService() {
        const window = make(); window.page.accounts = [account()];
        clickPage(window, "onlineAccountsRemove");
        const dialog = control(window, "onlineAccountsRemoveDialog");
        tryCompare(dialog, "opened", true);
        window.page.accounts = [];
        tryCompare(dialog, "opened", false); compare(removeSpy.count, 0);
        window.page.accounts = [account()];
        clickPage(window, "onlineAccountsRemove"); tryCompare(dialog, "opened", true);
        window.page.serviceAvailable = false;
        tryCompare(dialog, "opened", false); compare(removeSpy.count, 0);
    }
    function test_savedAndVerifiedRemainDistinctAndUseSharedTime() {
        const window = make(); window.page.accounts = [account()];
        verify(window.page.statusText("saved").indexOf("not checked") >= 0);
        verify(window.page.statusText("connected").indexOf("Verified") >= 0);
        const timestamp = control(window, "onlineAccountsLastChecked");
        const shared = ShellTime.formatDateTime(new Date(window.page.accounts[0].lastChecked));
        verify(timestamp.text.indexOf(shared) >= 0);
        preferences.timeHourCycle = "12h";
        tryVerify(() => timestamp.text.indexOf(ShellTime.formatDateTime(new Date(window.page.accounts[0].lastChecked))) >= 0);
        clickPage(window, "onlineAccountsCheck");
        compare(checkSpy.count, 1); compare(checkSpy.signalArguments[0][0], "one");
    }
    function test_pendingRemovalOnlyOffersRetryRemoval() {
        const window = make(); window.page.accounts = [account("one", "removal-pending")];
        verify(!control(window, "onlineAccountsCheck").enabled);
        verify(!control(window, "onlineAccountsReconnect").enabled);
        verify(control(window, "onlineAccountsRemove").enabled);
        compare(control(window, "onlineAccountsRemove").text, "Retry removal");
    }
    function test_busyPreventsDuplicateActionsAndExposesCancel() {
        const window = make(); window.page.accounts = [account()];
        window.page.operation = "add"; window.page.busy = true;
        verify(!control(window, "onlineAccountsAdd").enabled);
        verify(!control(window, "onlineAccountsCheck").enabled);
        verify(!control(window, "onlineAccountsRemove").enabled);
        clickPage(window, "onlineAccountsCancelOperation"); compare(cancelSpy.count, 1);
        window.page.operation = "remove";
        verify(!control(window, "onlineAccountsCancelOperation").visible);
    }
    function test_compactLayout_data() {
        return [{tag: "dark-ltr", mode: "dark", rtl: false}, {tag: "light-ltr", mode: "light", rtl: false},
            {tag: "dark-rtl", mode: "dark", rtl: true}, {tag: "light-rtl", mode: "light", rtl: true}];
    }
    function test_compactLayout(data) {
        ShellTheme.previewMode = data.mode;
        const window = make();
        window.page.LayoutMirroring.enabled = data.rtl;
        window.page.LayoutMirroring.childrenInherit = true;
        const sample = account();
        sample.identity = "very-long-".repeat(20);
        sample.server = "https://" + "long-address-".repeat(15) + ".example.test/nextcloud";
        window.page.accounts = [sample];
        wait(50);
        const scroll = control(window, "onlineAccountsScroll");
        verify(scroll.contentItem.contentWidth <= scroll.availableWidth + 1);
        for (const name of ["onlineAccountsAdd", "onlineAccountsCheck", "onlineAccountsReconnect", "onlineAccountsRemove"]) {
            const item = control(window, name);
            verify(item.height >= 44, name);
            const position = item.mapToItem(window.page, 0, 0);
            verify(position.x >= -1, name + " left");
            verify(position.x + item.width <= window.page.width + 1, name + " right");
        }
        clickPage(window, "onlineAccountsRemove");
        const dialog = control(window, "onlineAccountsRemoveDialog");
        tryCompare(dialog, "opened", true);
        verify(dialog.width <= window.width); verify(dialog.height <= window.height);
        verify(control(window, "onlineAccountsRemoveCancel").height >= 44);
        verify(control(window, "onlineAccountsRemoveConfirm").height >= 44);
    }
    function test_serviceModelV1KeepsStandardsActionsUnavailable() {
        const window = make();
        window.page.serviceModelVersion = 1;
        window.page.accounts = [googleAccount()];
        const calendar = control(window, "onlineAccountsCalendars");
        const email = control(window, "onlineAccountsEmailService");
        const files = control(window, "onlineAccountsFilesService");
        const security = control(window, "onlineAccountsSecurity");
        compare(control(window, "onlineAccountsCalendarStatus").text, "Unavailable in this build");
        compare(control(window, "onlineAccountsEmailServiceStatus").text, "Unavailable in this build");
        compare(control(window, "onlineAccountsFilesServiceStatus").text, "Unavailable in this build");
        verify(control(window, "onlineAccountsEmailServiceSummary").text.indexOf("Gmail permission was not requested") >= 0);
        verify(control(window, "onlineAccountsFilesServiceSummary").text.indexOf("Google Drive permission was not requested") >= 0);
        verify(!control(window, "onlineAccountsEmailConnect").visible);
        verify(!control(window, "onlineAccountsEmailCheck").visible);
        verify(!control(window, "onlineAccountsEmailDisconnect").visible);
        verify(!control(window, "onlineAccountsFilesOpen").visible);
        verify(!control(window, "onlineAccountsFilesCheck").visible);
        verify(!control(window, "onlineAccountsFilesDisconnect").visible);
        verify(!email.activeFocusOnTab);
        verify(!files.activeFocusOnTab);
        verify(calendar.Accessible.name.indexOf("Calendar") >= 0);
        verify(email.Accessible.name.indexOf("Unavailable in this build") >= 0);
        verify(files.Accessible.name.indexOf("Unavailable in this build") >= 0);
        verify(security.Accessible.name.indexOf("Security & connection") >= 0);

    }
    function test_serviceModelV2ShowsIndependentConnectionDetails() {
        const window = make();
        window.page.serviceModelVersion = 2;
        window.page.accounts = [standardsAccount("mailbox", true)];
        compare(control(window, "onlineAccountsEmailServiceStatus").text, "Connected");
        compare(control(window, "onlineAccountsFilesServiceStatus").text, "Connected");
        verify(control(window, "onlineAccountsEmailServiceSummary").text.indexOf("without reading messages") >= 0);
        verify(control(window, "onlineAccountsFilesServiceSummary").text.indexOf("without listing or transferring files") >= 0);
        verify(control(window, "onlineAccountsEmailIncoming").text.indexOf("imap.mailbox.org:993") >= 0);
        verify(control(window, "onlineAccountsEmailIncoming").text.indexOf("implicit TLS") >= 0);
        verify(control(window, "onlineAccountsEmailOutgoing").text.indexOf("smtp.mailbox.org:465") >= 0);
        verify(control(window, "onlineAccountsFilesRoot").text.indexOf("User store") >= 0);
        verify(control(window, "onlineAccountsFilesRoot").text.indexOf("https://dav.mailbox.org/") >= 0);
        verify(control(window, "onlineAccountsFilesCapabilities").text.indexOf("1, 3") >= 0);
        verify(control(window, "onlineAccountsFilesQuota").text.indexOf("9007199254740993") >= 0,
            "Lossless quota strings must reach the UI without JavaScript number conversion");
        for (const name of ["onlineAccountsEmailConnect", "onlineAccountsEmailCheck", "onlineAccountsEmailDisconnect",
                            "onlineAccountsFilesOpen", "onlineAccountsFilesCheck", "onlineAccountsFilesDisconnect"])
            verify(control(window, name).visible, name);
    }
    function test_registeredServiceConsent_data() {
        const rows = [];
        for (const provider of ["google", "microsoft"])
            for (const kind of ["calendar", "email", "files"])
                rows.push({tag: provider + "-" + kind, provider, kind});
        rows.push({tag: "microsoft-reauthorize", provider: "microsoft", kind: "email", connected: true});
        rows.push({tag: "fastmail-email", provider: "fastmail", kind: "email"});
        rows.push({tag: "fastmail-reauthorize", provider: "fastmail", kind: "email", connected: true});
        rows.push({tag: "dropbox-reauthorize", provider: "dropbox", kind: "files", connected: true});
        return rows;
    }
    function test_registeredServiceConsent(data) {
        const window = make(); window.page.serviceModelVersion = 3;
        window.page.googleAvailable = true; window.page.microsoftAvailable = true;
        window.page.fastmailAvailable = true; window.page.dropboxAvailable = true;
        window.page.accounts = [registeredAccount(data.provider, data.kind, data.connected)];
        const action = data.kind === "calendar" ? "onlineAccountsCalendarConnect"
            : data.kind === "email" ? "onlineAccountsEmailConnect" : "onlineAccountsFilesOpen";
        clickPage(window, action);
        const dialog = control(window, "onlineAccountsServiceAuthorizationDialog");
        tryCompare(dialog, "opened", true); compare(dialog.kind, data.kind);
        compare(dialog.accountId, "registered");
        const access = control(window, "onlineAccountsServiceAuthorizationAccess").text;
        verify(access.indexOf(data.kind === "calendar" ? "calendars" : data.kind === "email" ? "mail" : "files") >= 0);
        compare(access.includes("Microsoft profile"), data.provider === "microsoft" && data.kind === "email");
        tryVerify(() => control(window, "onlineAccountsServiceAuthorizationCancel").activeFocus);
        keyClick(Qt.Key_Escape); tryCompare(dialog, "opened", false);
        compare(serviceAuthorizationSpy.count + dropboxAddSpy.count, 0);
        clickPage(window, action); tryCompare(dialog, "opened", true);
        mouseClick(control(window, "onlineAccountsServiceAuthorizationContinue"));
        if (data.provider === "dropbox") {
            compare(dropboxAddSpy.count, 1);
            compare(dropboxAddSpy.signalArguments[0][0], "registered");
            compare(serviceAuthorizationSpy.count + filesConnectSpy.count, 0);
            return;
        }
        compare(serviceAuthorizationSpy.count, 1);
        compare(serviceAuthorizationSpy.signalArguments[0][0], "registered");
        compare(serviceAuthorizationSpy.signalArguments[0][1], data.kind);
        compare(googleAddSpy.count + microsoftAddSpy.count + fastmailAddSpy.count + dropboxAddSpy.count, 0);
        if (data.kind === "calendar") {
            compare(control(window, "onlineAccountsSharingStatus").visible, false);
            compare(control(window, "onlineAccountsSharingEnable").visible, false);
        }
    }
    function test_fastmailPasswordRoute_data() {
        return [{tag: "unregistered"}, {tag: "registered", registered: true},
            {tag: "mail-attached-to-browser", browser: true, registered: true},
            {tag: "calendar-account", calendar: true, registered: true},
            {tag: "security-reconnect", shortcut: true}];
    }
    function test_fastmailPasswordRoute(data) {
        const window = make(); window.page.serviceModelVersion = 6;
        window.page.fastmailAvailable = Boolean(data.registered);
        const record = data.calendar ? caldavAccount("fastmail") : standardsAccount("fastmail", true);
        if (!data.calendar) {
            record.email.incoming.host = "imap.fastmail.com";
            record.email.outgoing.host = "smtp.fastmail.com";
            delete record.files;
            record.services.files = standardsAccount("fastmail").services.files;
            if (data.browser) record.server = fastmailAccount().server;
        }
        window.page.accounts = [record];
        const action = data.shortcut ? "onlineAccountsReconnect" : "onlineAccountsEmailConnect";
        verify(control(window, action).enabled && control(window, action).visible);
        clickPage(window, action);
        const dialog = control(window, "onlineAccountsMailDialog");
        tryCompare(dialog, "opened", true);
        compare(dialog.accountId, record.id);
        compare(control(window, "onlineAccountsIncomingHost").text, "imap.fastmail.com");
        compare(control(window, "onlineAccountsOutgoingHost").text, "smtp.fastmail.com");
        control(window, "onlineAccountsIncomingPassword").text = "synthetic-app-password";
        mouseClick(control(window, "onlineAccountsMailConnect"));
        compare(mailConnectSpy.count, 1);
        compare(mailConnectSpy.signalArguments[0][0], record.id);
        compare(mailConnectSpy.signalArguments[0][1], "fastmail");
        compare(serviceAuthorizationSpy.count + fastmailAddSpy.count, 0);
    }
    function test_fastmailBrowserReconnectStaysBrowserWhenRegistrationMissing() {
        const window = make(); window.page.serviceModelVersion = 6;
        window.page.caldavAvailable = true;
        const record = registeredAccount("fastmail", "email", true);
        record.services.email.readiness = "registration-unavailable";
        window.page.accounts = [record];
        verify(!control(window, "onlineAccountsEmailConnect").enabled);
        clickPage(window, "onlineAccountsReconnect");
        const dialog = control(window, "onlineAccountsAddDialog");
        tryCompare(dialog, "opened", true);
        compare(dialog.selectedKind, "account");
        verify(control(window, "onlineAccountsFastmailUnavailable").visible);
        verify(!control(window, "onlineAccountsContinue").enabled);
    }
    function test_microsoftFilesReadiness_data() {
        return [{tag: "legacy-empty-root", empty: true, status: "No drive available"},
            {tag: "first-connection", newGrant: true, error: "discovery-unavailable", status: "No drive available"},
            {tag: "drive-unavailable", error: "discovery-unavailable", status: "No drive available"},
            {tag: "drive-changed", error: "identity-mismatch", status: "Drive changed"},
            {tag: "registration-missing", empty: true, unavailable: true, status: "Provider setup unavailable"}];
    }
    function test_microsoftFilesReadiness(data) {
        const window = make(); window.page.serviceModelVersion = 6;
        const record = registeredAccount("microsoft", "files", !data.newGrant);
        if (data.empty) record.files.resourceId = "";
        if (data.unavailable) record.services.files.readiness = "registration-unavailable";
        if (data.error) {
            record.services.files.connectionErrorCode = data.error;
            record.services.files.validation = "failed";
        }
        window.page.accounts = [record];
        const status = control(window, "onlineAccountsFilesServiceStatus");
        compare(status.text, data.status);
        verify(!control(window, "onlineAccountsFilesRoot").visible);
        verify(!control(window, "onlineAccountsFilesCapabilities").visible);
        const summary = control(window, "onlineAccountsFilesServiceSummary").text;
        verify(summary.indexOf(data.tag === "drive-changed" ? "Disconnect Files" : "OneDrive") >= 0);
        compare(control(window, "onlineAccountsFilesDisconnect").visible, !data.newGrant);
        window.page.accounts = [registeredAccount("microsoft", "files", true)];
        compare(status.text, "Connected");
        verify(control(window, "onlineAccountsFilesRoot").visible);
    }
    function test_registeredProviderApiProjection_data() {
        return [{tag: "google-calendar", provider: "google", kind: "calendar"},
            {tag: "microsoft-email", provider: "microsoft", kind: "email"},
            {tag: "fastmail-email", provider: "fastmail", kind: "email"},
            {tag: "dropbox-files", provider: "dropbox", kind: "files"}];
    }
    function test_registeredProviderApiProjection(data) {
        const window = make(); window.page.serviceModelVersion = 3;
        window.page.calendarSharingAvailable = true;
        window.page.accounts = [registeredAccount(data.provider, data.kind, true)];
        const prefix = data.kind === "calendar" ? "onlineAccountsCalendar"
            : data.kind === "email" ? "onlineAccountsEmail" : "onlineAccountsFiles";
        compare(control(window, data.kind === "calendar" ? "onlineAccountsCalendarStatus" : prefix + "ServiceStatus").text, "Connected");
        if (data.kind === "calendar") {
            verify(control(window, "onlineAccountsCalendarApiAccess").text.indexOf("Provider API") >= 0);
            compare(control(window, "onlineAccountsSharingStatus").visible, false);
            compare(control(window, "onlineAccountsSharingEnable").visible, false);
        } else if (data.kind === "email") {
            compare(control(window, "onlineAccountsEmailIncoming").visible, false);
            compare(control(window, "onlineAccountsEmailOutgoing").visible, false);
            verify(control(window, "onlineAccountsEmailServiceSummary").text.indexOf("without reading messages") >= 0);
        } else {
            compare(control(window, "onlineAccountsFilesRoot").text, "Provider Files");
            verify(control(window, "onlineAccountsFilesCapabilities").text.indexOf("Provider API access: Read, Write") >= 0);
            verify(control(window, "onlineAccountsFilesServiceSummary").text.indexOf("No files were listed") >= 0);
            compare(control(window, "onlineAccountsFilesQuota").visible, false);
        }
        const disconnect = data.kind === "calendar" ? "onlineAccountsCalendarDisconnect"
            : data.kind === "email" ? "onlineAccountsEmailDisconnect" : "onlineAccountsFilesDisconnect";
        clickPage(window, disconnect);
        const dialog = control(window, "onlineAccountsServiceDisconnectDialog");
        tryCompare(dialog, "opened", true); compare(dialog.kind, data.kind);
        verify(control(window, "onlineAccountsServiceDisconnectConfirm").enabled);
        mouseClick(control(window, "onlineAccountsServiceDisconnectCancel"));
        tryCompare(dialog, "opened", false);
        compare(calendarsDisconnectSpy.count + emailDisconnectSpy.count + filesDisconnectSpy.count, 0);
        clickPage(window, disconnect); tryCompare(dialog, "opened", true);
        mouseClick(control(window, "onlineAccountsServiceDisconnectConfirm"));
        const routed = data.kind === "calendar" ? calendarsDisconnectSpy
            : data.kind === "email" ? emailDisconnectSpy : filesDisconnectSpy;
        compare(routed.count, 1); compare(routed.signalArguments[0][0], "registered");
    }
    function test_dropboxFilesOnlyPickerAndReview() {
        const window = make(); window.page.serviceModelVersion = 3;
        window.page.openAdd("");
        const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        const picker = control(window, "onlineAccountsProvider");
        picker.currentIndex = picker.providers.indexOf("dropbox");
        compare(picker.currentProvider, "dropbox"); compare(dialog.selectedKind, "files");
        compare(window.page.providerKinds("dropbox", false).join(","), "files");
        mouseClick(control(window, "onlineAccountsReview"));
        tryCompare(dialog, "reviewing", true);
        compare(control(window, "onlineAccountsDropboxUnavailable").visible, true);
        compare(control(window, "onlineAccountsContinue").enabled, false);
        window.page.dropboxAvailable = true;
        compare(control(window, "onlineAccountsDropboxUnavailable").visible, false);
        verify(control(window, "onlineAccountsAccessDisclosure").text.indexOf("without listing or transferring files") >= 0);
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(dropboxAddSpy.count, 1); compare(dropboxAddSpy.signalArguments[0][0], "");
        compare(filesConnectSpy.count, 0);
        window.page.serviceModelVersion = 2;
        compare(window.page.providerKinds("dropbox", false).length, 0);
    }
    function test_protonPickerAvailabilityAndServiceKinds() {
        const window = make(); window.page.serviceModelVersion = 4;
        window.page.openAdd("");
        const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        const picker = control(window, "onlineAccountsProvider");
        picker.currentIndex = picker.providers.indexOf("proton");
        tryCompare(picker, "currentProvider", "proton");
        compare(window.page.providerKinds("proton", false).join(","), "email,files");
        tryCompare(dialog, "selectedKind", "email");
        const method = visualChild(picker, "accountProviderMethod-proton"); verify(method !== null);
        compare(method.text, "Install an official companion");
        verify(control(window, "onlineAccountsReview").enabled,
            "The setup dialog must remain inspectable when a companion is unavailable");
        window.page.protonMailAvailable = true;
        compare(method.text, "Mail Bridge");
        window.page.protonDriveAvailable = true;
        compare(method.text, "Mail Bridge or Drive CLI");
        window.page.protonMailAvailable = false;
        compare(method.text, "Drive CLI");
        window.page.serviceModelVersion = 3;
        compare(window.page.providerKinds("proton", false).length, 0);
    }
    function test_protonMissingBridgeExplanation() {
        const window = make(); window.page.serviceModelVersion = 4;
        window.page.protonMailAvailable = false;
        window.page.openAdd("");
        const picker = control(window, "onlineAccountsProvider");
        picker.currentIndex = picker.providers.indexOf("proton");
        mouseClick(control(window, "onlineAccountsReview"));
        const dialog = control(window, "onlineAccountsProtonDialog"); tryCompare(dialog, "opened", true);
        const warning = textChildContaining(dialog.contentItem, "3.26.0");
        verify(warning !== null && warning.visible);
        verify(warning.text.includes("Proton Mail Bridge was not found as a trusted system executable."));
        compare(warning.Accessible.role, Accessible.AlertMessage);
        verify(!control(window, "onlineAccountsProtonConnect").enabled);
        window.page.protonMailAvailable = true;
        tryCompare(warning, "visible", false);
    }
    function test_protonMailChooserSubmissionNormalizesFingerprintAndClearsSecrets() {
        const window = make(); window.page.serviceModelVersion = 4; window.page.protonMailAvailable = true;
        window.page.openAdd("");
        const picker = control(window, "onlineAccountsProvider");
        picker.currentIndex = picker.providers.indexOf("proton");
        mouseClick(control(window, "onlineAccountsReview"));
        const dialog = control(window, "onlineAccountsProtonDialog"); tryCompare(dialog, "opened", true);
        compare(dialog.serviceKind, "email"); compare(dialog.reconnectAccountId, "");
        const mailbox = control(window, "onlineAccountsProtonMailbox");
        const password = control(window, "onlineAccountsProtonBridgePassword");
        const certificate = control(window, "onlineAccountsProtonCertificate");
        const imapPort = control(window, "onlineAccountsProtonImapPort");
        const smtpPort = control(window, "onlineAccountsProtonSmtpPort");
        const imapSecurity = control(window, "onlineAccountsProtonImapSecurity");
        const smtpSecurity = control(window, "onlineAccountsProtonSmtpSecurity");
        const certificateStatus = control(window, "onlineAccountsProtonCertificateStatus");
        compare(password.echoMode, TextInput.Password);
        compare(imapPort.value, 1143); compare(smtpPort.value, 1025);
        compare(imapSecurity.currentIndex, 1); compare(smtpSecurity.currentIndex, 1);
        compare(imapPort.Accessible.name, "Proton Bridge IMAP port");
        compare(imapSecurity.Accessible.name, "Proton Bridge IMAP transport security");
        compare(smtpPort.Accessible.name, "Proton Bridge SMTP port");
        compare(smtpSecurity.Accessible.name, "Proton Bridge SMTP transport security");
        certificate.text = "not-a-fingerprint";
        compare(certificateStatus.Accessible.role, Accessible.AlertMessage);
        compare(certificate.Accessible.description, certificateStatus.text);
        mailbox.text = " sample@example.invalid "; password.text = "synthetic-bridge-password";
        certificate.text = "AA:".repeat(31) + "AA";
        compare(certificateStatus.Accessible.role, Accessible.StaticText);
        const submit = control(window, "onlineAccountsProtonConnect"); verify(submit.enabled);
        mouseClick(submit);
        compare(protonMailConnectSpy.count, 1);
        compare(Array.from(protonMailConnectSpy.signalArguments[0]), ["", "sample@example.invalid",
            "synthetic-bridge-password", 1143, "starttls-required", 1025,
            "starttls-required", "aa".repeat(32)]);
        compare(protonDriveConnectSpy.count, 0);
        tryCompare(dialog, "opened", false);
        compare(mailbox.text, ""); compare(password.text, ""); compare(certificate.text, "");
    }
    function test_protonDriveChooserRoutesOnlyDriveSignal() {
        const window = make(); window.page.serviceModelVersion = 4; window.page.protonDriveAvailable = true;
        window.page.openAdd("");
        const addDialog = control(window, "onlineAccountsAddDialog");
        const picker = control(window, "onlineAccountsProvider");
        picker.currentIndex = picker.providers.indexOf("proton");
        tryVerify(() => visualChild(addDialog.contentItem, "onlineAccountsKind-files") !== null);
        visualChild(addDialog.contentItem, "onlineAccountsKind-files").clicked();
        tryCompare(addDialog, "selectedKind", "files");
        mouseClick(control(window, "onlineAccountsReview"));
        const dialog = control(window, "onlineAccountsProtonDialog"); tryCompare(dialog, "opened", true);
        compare(dialog.serviceKind, "files"); compare(dialog.reconnectAccountId, "");
        const submit = control(window, "onlineAccountsProtonConnect"); verify(submit.enabled);
        mouseClick(submit);
        compare(protonDriveConnectSpy.count, 1);
        compare(Array.from(protonDriveConnectSpy.signalArguments[0]), [""]);
        compare(protonMailConnectSpy.count, 0);
        tryCompare(dialog, "opened", false);
    }
    function test_protonSecretsClearOnEveryDismissal_data() {
        return ["reject", "escape", "hide", "outage", "version", "account-loss", "companion-loss"]
            .map(tag => ({tag}));
    }
    function test_protonSecretsClearOnEveryDismissal(data) {
        const window = make(); window.page.serviceModelVersion = 4; window.page.protonMailAvailable = true;
        window.page.accounts = [protonAccount("email", true)];
        window.page.openEmail(window.page.accounts[0]);
        const dialog = control(window, "onlineAccountsProtonDialog"); tryCompare(dialog, "opened", true);
        const mailbox = control(window, "onlineAccountsProtonMailbox");
        const password = control(window, "onlineAccountsProtonBridgePassword");
        const certificate = control(window, "onlineAccountsProtonCertificate");
        mailbox.text = "sample@example.invalid"; password.text = "synthetic-bridge-password";
        certificate.text = "aa".repeat(32);
        if (data.tag === "reject") dialog.reject();
        else if (data.tag === "escape") keyClick(Qt.Key_Escape);
        else if (data.tag === "hide") window.page.visible = false;
        else if (data.tag === "outage") window.page.serviceAvailable = false;
        else if (data.tag === "version") window.page.serviceModelVersion = 3;
        else if (data.tag === "account-loss") window.page.accounts = [];
        else window.page.protonMailAvailable = false;
        tryCompare(dialog, "opened", false);
        compare(mailbox.text, ""); compare(password.text, ""); compare(certificate.text, "");
        compare(protonMailConnectSpy.count, 0); compare(protonDriveConnectSpy.count, 0);
    }
    function test_protonSecondServiceStartsSeparateLink_data() {
        return [{tag: "add-mail", mail: true}, {tag: "add-drive", mail: false}];
    }
    function test_protonSecondServiceStartsSeparateLink(data) {
        const window = make(); window.page.serviceModelVersion = 6;
        window.page.protonMailAvailable = true; window.page.protonDriveAvailable = true;
        window.page.accounts = [protonAccount(data.mail ? "files" : "email")];
        const summary = control(window, data.mail ? "onlineAccountsEmailServiceSummary" : "onlineAccountsFilesServiceSummary");
        verify(summary.text.indexOf("separate account") >= 0);
        clickPage(window, data.mail ? "onlineAccountsEmailConnect" : "onlineAccountsFilesOpen");
        const dialog = control(window, "onlineAccountsProtonDialog");
        tryCompare(dialog, "opened", true);
        compare(dialog.reconnectAccountId, "");
        compare(dialog.serviceKind, data.mail ? "email" : "files");
        if (data.mail) {
            control(window, "onlineAccountsProtonMailbox").text = "sample@example.invalid";
            control(window, "onlineAccountsProtonBridgePassword").text = "synthetic-bridge-password";
            control(window, "onlineAccountsProtonCertificate").text = "aa".repeat(32);
        }
        mouseClick(control(window, "onlineAccountsProtonConnect"));
        const spy = data.mail ? protonMailConnectSpy : protonDriveConnectSpy;
        compare(spy.count, 1);
        compare(spy.signalArguments[0][0], "");
        compare(mailConnectSpy.count + filesConnectSpy.count, 0);
    }
    function test_protonCompanionDetailsAndScopedActions_data() {
        return [{tag: "mail", kind: "email"}, {tag: "drive", kind: "files"}];
    }
    function test_protonCompanionDetailsAndScopedActions(data) {
        const window = make(); window.page.serviceModelVersion = 4;
        window.page.protonMailAvailable = true; window.page.protonDriveAvailable = true;
        window.page.accounts = [protonAccount(data.kind, true)];
        verify(control(window, "onlineAccountsConnectionMethod").text.toLowerCase().indexOf("official") >= 0);
        verify(control(window, "onlineAccountsConnectionMethod").text.toLowerCase().indexOf("companion") >= 0);
        verify(control(window, "onlineAccountsCompanionVersion").text.indexOf(data.kind === "email" ? "3.27.0" : "0.8.0") >= 0);
        verify(control(window, "onlineAccountsSecretStorage").text.indexOf(data.kind === "email" ? "Bridge" : "Drive CLI") >= 0);
        const relinkName = data.kind === "email" ? "onlineAccountsEmailConnect" : "onlineAccountsFilesOpen";
        compare(control(window, relinkName).text, data.kind === "email" ? "Relink Bridge" : "Relink CLI");
        clickPage(window, relinkName);
        const protonDialog = control(window, "onlineAccountsProtonDialog");
        tryCompare(protonDialog, "opened", true); compare(protonDialog.reconnectAccountId, "proton");
        compare(protonDialog.serviceKind, data.kind); protonDialog.reject();
        tryCompare(protonDialog, "opened", false);

        clickPage(window, data.kind === "email" ? "onlineAccountsEmailCheck" : "onlineAccountsFilesCheck");
        const check = data.kind === "email" ? emailCheckSpy : filesCheckSpy;
        compare(check.count, 1); compare(check.signalArguments[0][0], "proton");
        clickPage(window, data.kind === "email" ? "onlineAccountsEmailDisconnect" : "onlineAccountsFilesDisconnect");
        const disconnect = control(window, "onlineAccountsServiceDisconnectDialog");
        tryCompare(disconnect, "opened", true); compare(disconnect.kind, data.kind);
        verify(textChildContaining(disconnect.contentItem, data.kind === "email"
            ? "does not log out" : "does not run CLI logout") !== null,
            "The disconnect disclosure must explain the selected Proton companion boundary");
        mouseClick(control(window, "onlineAccountsServiceDisconnectConfirm"));
        const disconnected = data.kind === "email" ? emailDisconnectSpy : filesDisconnectSpy;
        compare(disconnected.count, 1); compare(disconnected.signalArguments[0][0], "proton");
    }
    function test_protonDialogCompactAndMirrored_data() {
        return [{tag: "mail-ltr", kind: "email", rtl: false}, {tag: "mail-rtl", kind: "email", rtl: true},
            {tag: "drive-ltr", kind: "files", rtl: false}, {tag: "drive-rtl", kind: "files", rtl: true}];
    }
    function test_protonDialogCompactAndMirrored(data) {
        const window = make(); window.page.serviceModelVersion = 4;
        window.page.protonMailAvailable = true; window.page.protonDriveAvailable = true;
        window.page.LayoutMirroring.enabled = data.rtl; window.page.LayoutMirroring.childrenInherit = true;
        window.page.accounts = [protonAccount(data.kind, true)];
        if (data.kind === "email") window.page.openEmail(window.page.accounts[0]);
        else window.page.openFiles(window.page.accounts[0]);
        const dialog = control(window, "onlineAccountsProtonDialog"); tryCompare(dialog, "opened", true);
        verify(dialog.width <= window.width); verify(dialog.height <= window.height);
        const submit = control(window, "onlineAccountsProtonConnect"); verify(submit.height >= 44);
        const point = submit.mapToItem(window.contentItem, 0, 0);
        verify(point.x >= -1 && point.x + submit.width <= window.width + 1);
        verify(point.y >= -1 && point.y + submit.height <= window.height + 1);
        verify(dialog.contentItem.contentItem.contentWidth <= dialog.contentItem.availableWidth + 1,
            "Proton fields must not create horizontal overflow in compact or RTL layouts");
        if (data.kind === "email") {
            for (const name of ["onlineAccountsProtonMailbox", "onlineAccountsProtonBridgePassword",
                     "onlineAccountsProtonImapPort", "onlineAccountsProtonSmtpPort",
                     "onlineAccountsProtonCertificate"])
                verify(control(window, name).width <= dialog.contentItem.availableWidth + 1, name);
            focusAndVerifyVisible(window, dialog.contentItem,
                control(window, "onlineAccountsProtonCertificate"));
            focusAndVerifyVisible(window, dialog.contentItem,
                control(window, "onlineAccountsProtonMailbox"));
        }
    }
    function test_iCloudDriveDialogConnectIsExplicitAndClearsSecrets() {
        const window = createTemporaryObject(iCloudDriveDialogHarness, testCase);
        verify(window !== null);
        const dialog = window.dialog;
        dialog.available = true;
        dialog.openFor("");
        tryCompare(dialog, "opened", true);

        const identifier = control(window, "onlineAccountsICloudDriveAppleId");
        const password = control(window, "onlineAccountsICloudDrivePrimaryPassword");
        const retain = control(window, "onlineAccountsICloudDriveRetainPassword");
        const action = control(window, "onlineAccountsICloudDriveAction");
        const badge = control(window, "onlineAccountsICloudDriveExperimentalBadge");
        compare(badge.text, "Experimental");
        compare(badge.Accessible.name, "Experimental iCloud Drive adapter");
        verify(textChildContaining(dialog.contentItem, "not an app-specific password") !== null);
        verify(textChildContaining(dialog.contentItem,
                                   "does not fetch root metadata or list, download, upload") !== null);
        compare(identifier.maximumLength, 254);
        compare(password.maximumLength, 1024);
        compare(password.echoMode, TextInput.Password);
        compare(identifier.Accessible.name, "Apple Account email");
        compare(password.Accessible.name, "Apple Account password");
        compare(retain.checked, false);
        verify(!action.enabled);

        identifier.text = "not-an-email";
        password.text = "synthetic-primary-password";
        verify(!action.enabled, "The dialog must not enable a request the service will reject");

        identifier.text = " sample@example.invalid ";
        password.text = "synthetic-primary-password";
        retain.checked = true;
        verify(action.enabled);
        mouseClick(action);
        compare(window.connectArguments, ["sample@example.invalid", "synthetic-primary-password", true]);
        compare(password.text, "");
        compare(retain.checked, false);
        compare(window.submittedChallenge, "");
        verify(dialog.opened, "The backend owns completion and any following challenge");
        dialog.close();
        tryCompare(dialog, "opened", false);
        compare(identifier.text, "");
    }
    function test_iCloudDriveDialogChallengeStates_data() {
        return [
            {tag: "two-factor", kind: "two-factor", phrase: "trusted Apple device", action: "code"},
            {tag: "sms", kind: "sms", phrase: "trusted phone number", action: "code"},
            {tag: "adp", kind: "adp", phrase: "can remain enabled", action: "retry"},
            {tag: "terms", kind: "terms", phrase: "review updated terms", action: "retry"},
            {tag: "security-key", kind: "security-key", phrase: "security-key flow", action: "none"},
            {tag: "rate-limited", kind: "rate-limited", phrase: "Stop retrying", action: "none"}
        ];
    }
    function test_iCloudDriveDialogChallengeStates(data) {
        const window = createTemporaryObject(iCloudDriveDialogHarness, testCase);
        verify(window !== null);
        const dialog = window.dialog;
        dialog.available = true;
        dialog.challengeKind = data.kind;
        dialog.challengeHint = "";
        dialog.openFor("sample@example.invalid");
        tryCompare(dialog, "opened", true);
        verify(textChildContaining(dialog.contentItem, data.phrase) !== null, data.phrase);
        const action = control(window, "onlineAccountsICloudDriveAction");

        if (data.action === "code") {
            const challenge = control(window, "onlineAccountsICloudDriveChallenge");
            const smsFallback = control(window, "onlineAccountsICloudDriveUseSms");
            verify(challenge.visible);
            verify(!smsFallback.visible, "SMS fallback requires the backend's closed capability marker");
            verify(smsFallback.height >= 44);
            compare(challenge.maximumLength, 6);
            compare(challenge.echoMode, TextInput.Password);
            verify(challenge.Accessible.name.indexOf("verification code") >= 0);
            challenge.text = "123";
            verify(!dialog.challengeInputValid);
            verify(!action.enabled);
            challenge.text = "123456";
            verify(dialog.challengeInputValid);
            verify(action.enabled);
            mouseClick(action);
            compare(window.submittedChallenge, "123456");
            compare(challenge.text, "");
            compare(window.retryCount, 0);
        } else if (data.action === "retry") {
            compare(action.text, "Retry");
            verify(action.visible);
            verify(action.enabled);
            mouseClick(action);
            compare(window.retryCount, 1);
            compare(window.submittedChallenge, "");
        } else {
            verify(!action.visible);
            compare(window.retryCount, 0);
            compare(window.submittedChallenge, "");
        }
        dialog.close();
    }
    function test_iCloudDriveSmsFallbackRequiresClosedCapabilityMarker() {
        const window = createTemporaryObject(iCloudDriveDialogHarness, testCase);
        verify(window !== null);
        const dialog = window.dialog;
        dialog.available = true;
        dialog.challengeKind = "two-factor";
        dialog.challengeHint = "sms-available";
        dialog.openFor("sample@example.invalid");
        tryCompare(dialog, "opened", true);
        const smsFallback = control(window, "onlineAccountsICloudDriveUseSms");
        const smsLimit = control(window, "onlineAccountsICloudDriveSmsLimit");
        verify(smsFallback.visible);
        verify(smsFallback.height >= 44);
        verify(smsLimit.visible);
        verify(smsLimit.text.indexOf("multiple numbers") >= 0);
        verify(textChildContaining(dialog.contentItem, "sms-available") === null,
            "The closed SMS capability marker must never be rendered as user-facing text");
        smsFallback.clicked();
        compare(window.submittedChallenge, "sms");
        dialog.close();
    }
    function test_iCloudDriveDialogSecretsClearOnDismissal_data() {
        return ["reject", "escape", "close", "unavailable"].map(reason => ({tag: reason, reason}));
    }
    function test_iCloudDriveDialogSecretsClearOnDismissal(data) {
        const window = createTemporaryObject(iCloudDriveDialogHarness, testCase);
        verify(window !== null);
        const dialog = window.dialog;
        dialog.available = true;
        dialog.openFor("sample@example.invalid");
        tryCompare(dialog, "opened", true);
        const password = control(window, "onlineAccountsICloudDrivePrimaryPassword");
        const retain = control(window, "onlineAccountsICloudDriveRetainPassword");
        password.text = "synthetic-primary-password";
        retain.checked = true;

        if (data.reason === "reject") dialog.reject();
        else if (data.reason === "escape") keyClick(Qt.Key_Escape);
        else if (data.reason === "close") dialog.close();
        else dialog.available = false;

        if (data.reason !== "unavailable") tryCompare(dialog, "opened", false);
        compare(password.text, "");
        compare(retain.checked, false);
        compare(window.cancelCount, data.reason === "reject" || data.reason === "escape" ? 1 : 0);
        compare(window.connectArguments, []);
        if (dialog.opened) dialog.close();
    }
    function test_iCloudDriveDialogUnavailabilityClearsChallenge() {
        const window = createTemporaryObject(iCloudDriveDialogHarness, testCase);
        verify(window !== null);
        const dialog = window.dialog;
        dialog.available = true;
        dialog.challengeKind = "two-factor";
        dialog.openFor("sample@example.invalid");
        tryCompare(dialog, "opened", true);
        const challenge = control(window, "onlineAccountsICloudDriveChallenge");
        challenge.text = "123456";
        verify(dialog.challengeInputValid);
        dialog.available = false;
        compare(challenge.text, "");
        verify(!dialog.challengeInputValid);
        const dependencyWarning = control(window, "onlineAccountsICloudDriveDependencyWarning");
        verify(dependencyWarning.text.indexOf("exactly rclone 1.75.1") >= 0);
        compare(dependencyWarning.Accessible.role, Accessible.AlertMessage);
        dialog.close();
    }
    function test_iCloudDriveIsExistingAccountOnlyAndNeverUsesWebDav() {
        const window = make();
        window.page.serviceModelVersion = 5;
        window.page.accounts = [iCloudDriveAccount(false, "dependency-unavailable")];
        compare(window.page.providerKinds("icloud", false).indexOf("files"), -1);
        verify(window.page.providerKinds("icloud", true).indexOf("files") >= 0);

        const card = control(window, "onlineAccountsFilesService");
        compare(card.title, "iCloud Drive");
        compare(card.badgeText, "Experimental");
        verify(card.Accessible.name.indexOf("Experimental") >= 0);
        compare(control(window, "onlineAccountsFilesServiceBadge").text, "Experimental");
        verify(control(window, "onlineAccountsFilesServiceSummary").text.indexOf("exactly rclone 1.75.1") >= 0);
        verify(!control(window, "onlineAccountsFilesCheck").enabled,
            "A missing qualified worker must not expose a guaranteed-failure Drive-session check");

        clickPage(window, "onlineAccountsFilesOpen");
        const dialog = control(window, "onlineAccountsICloudDriveDialog");
        tryCompare(dialog, "opened", true);
        verify(!control(window, "onlineAccountsFilesDialog").opened,
            "iCloud Drive must never route through the generic WebDAV dialog");
        verify(textChildContaining(dialog.contentItem, "exactly rclone 1.75.1 at /usr/bin/rclone") !== null);
        verify(!control(window, "onlineAccountsICloudDriveAction").enabled);
        dialog.close();

        const principalAccount = iCloudDriveAccount(false, "dependency-unavailable");
        principalAccount.identity = "https://calendar.example.test/principals/users/sample/";
        principalAccount.displayName = "Sample calendar";
        window.page.accounts = [principalAccount];
        window.page.openFiles(window.page.accounts[0]);
        tryCompare(dialog, "opened", true);
        compare(control(window, "onlineAccountsICloudDriveAppleId").text, "",
            "A CalDAV principal URL must never be shown as an Apple Account identifier");
        dialog.close();

        window.page.openAdd("");
        const picker = control(window, "onlineAccountsProvider");
        picker.currentIndex = 4;
        tryCompare(picker, "currentProvider", "icloud");
        verify(picker.methodText(4).indexOf("Experimental Drive") >= 0);
        verify(picker.methodDescription(4).indexOf("exactly rclone 1.75.1") >= 0);
        control(window, "onlineAccountsAddDialog").close();
    }
    function test_iCloudDrivePageConnectChallengeTerminalAndSuccessLifecycle() {
        const window = make();
        window.page.serviceModelVersion = 5;
        window.page.icloudDriveAvailable = true;
        window.page.accounts = [iCloudDriveAccount()];
        clickPage(window, "onlineAccountsFilesOpen");
        const dialog = control(window, "onlineAccountsICloudDriveDialog");
        tryCompare(dialog, "opened", true);
        compare(control(window, "onlineAccountsICloudDriveAppleId").text, "sample@example.invalid");
        control(window, "onlineAccountsICloudDrivePrimaryPassword").text = "synthetic-primary-password";
        control(window, "onlineAccountsICloudDriveRetainPassword").checked = true;
        mouseClick(control(window, "onlineAccountsICloudDriveAction"));
        compare(icloudDriveConnectSpy.count, 1);
        compare(Array.from(icloudDriveConnectSpy.signalArguments[0]), ["icloud", "sample@example.invalid",
            "synthetic-primary-password", true]);

        window.page.operation = "connect-icloud-files";
        window.page.busy = true;
        window.page.icloudDriveChallenge = "two-factor";
        window.page.icloudDriveChallengeHint = "sms-available";
        tryVerify(() => control(window, "onlineAccountsICloudDriveChallenge").enabled);
        verify(dialog.opened, "The challenge must remain visible while the account operation is active");
        verify(textChildContaining(dialog.contentItem, "sms-available") === null);
        control(window, "onlineAccountsICloudDriveUseSms").clicked();
        compare(icloudDriveChallengeSpy.count, 1);
        compare(icloudDriveChallengeSpy.signalArguments[0][0], "sms");

        window.page.icloudDriveChallenge = "adp";
        window.page.icloudDriveChallengeHint = "";
        window.page.operation = "";
        window.page.busy = false;
        wait(0);
        verify(dialog.opened, "A terminal ADP prompt must remain visible after the operation stops");
        verify(textChildContaining(dialog.contentItem, "can remain enabled") !== null);
        mouseClick(control(window, "onlineAccountsICloudDriveAction"));
        compare(icloudDrivePromptResetSpy.count, 1);

        window.page.icloudDriveChallenge = "";
        tryVerify(() => control(window, "onlineAccountsICloudDriveAppleId").visible);
        window.page.operation = "reconnect-icloud-files";
        window.page.busy = true;
        verify(dialog.opened);
        window.page.operation = "";
        window.page.busy = false;
        tryCompare(dialog, "opened", false);
    }
    function test_iCloudDrivePageHideCancelsOnlyAnActiveOperation() {
        const window = make();
        window.page.serviceModelVersion = 5;
        window.page.icloudDriveAvailable = true;
        window.page.accounts = [iCloudDriveAccount()];
        clickPage(window, "onlineAccountsFilesOpen");
        const dialog = control(window, "onlineAccountsICloudDriveDialog");
        tryCompare(dialog, "opened", true);

        window.page.operation = "connect-icloud-files";
        window.page.busy = true;
        window.page.icloudDriveChallenge = "two-factor";
        window.page.icloudDriveChallengeHint = "sms-available";
        tryVerify(() => control(window, "onlineAccountsICloudDriveChallenge").enabled);
        window.page.visible = false;
        tryCompare(dialog, "opened", false);
        compare(cancelSpy.count, 1,
            "Hiding the page must cancel an interactive iCloud Drive operation whose prompt can no longer be answered");
        compare(icloudDrivePromptResetSpy.count, 0);

        window.page.busy = false;
        window.page.operation = "";
        window.page.icloudDriveChallenge = "adp";
        window.page.icloudDriveChallengeHint = "";
        window.page.visible = true;
        window.page.openFiles(window.page.accounts[0]);
        tryCompare(dialog, "opened", true);
        verify(textChildContaining(dialog.contentItem, "can remain enabled") !== null);
        window.page.visible = false;
        tryCompare(dialog, "opened", false);
        compare(cancelSpy.count, 1,
            "Closing a terminal prompt after its operation ended must not send a stale cancellation");
        compare(icloudDrivePromptResetSpy.count, 0);
    }
    function test_iCloudDriveRetainedPasswordIsExplicitAndReconnectOnly() {
        const retainedWindow = make();
        retainedWindow.page.serviceModelVersion = 5;
        retainedWindow.page.icloudDriveAvailable = true;
        retainedWindow.page.accounts = [iCloudDriveAccount(true, "ready", "primary-password-retained")];
        clickPage(retainedWindow, "onlineAccountsFilesOpen");
        const retainedDialog = control(retainedWindow, "onlineAccountsICloudDriveDialog");
        tryCompare(retainedDialog, "opened", true);
        verify(retainedDialog.savedPasswordAvailable);
        compare(control(retainedWindow, "onlineAccountsICloudDrivePrimaryPassword").text, "");
        verify(control(retainedWindow, "onlineAccountsICloudDriveRetainPassword").checked);
        verify(textChildContaining(retainedDialog.contentItem, "already saved in Secret Service") !== null);
        const retainedAction = control(retainedWindow, "onlineAccountsICloudDriveAction");
        verify(retainedAction.enabled, "A retained-password reconnect must not require retyping the password");
        mouseClick(retainedAction);
        compare(icloudDriveConnectSpy.count, 1);
        compare(Array.from(icloudDriveConnectSpy.signalArguments[0]),
            ["icloud", "sample@example.invalid", "", true]);
        retainedDialog.close();
        tryCompare(retainedDialog, "opened", false);

        clickPage(retainedWindow, "onlineAccountsFilesOpen");
        tryCompare(retainedDialog, "opened", true);
        const downgradeRetention = control(retainedWindow,
            "onlineAccountsICloudDriveRetainPassword");
        verify(downgradeRetention.checked);
        downgradeRetention.checked = false;
        const downgradeAction = control(retainedWindow, "onlineAccountsICloudDriveAction");
        verify(downgradeAction.enabled,
            "A retained password can authorize this reconnect while being removed afterward");
        mouseClick(downgradeAction);
        compare(icloudDriveConnectSpy.count, 2);
        compare(Array.from(icloudDriveConnectSpy.signalArguments[1]),
            ["icloud", "sample@example.invalid", "", false]);
        retainedDialog.close();

        const sessionWindow = make();
        sessionWindow.page.serviceModelVersion = 5;
        sessionWindow.page.icloudDriveAvailable = true;
        sessionWindow.page.accounts = [iCloudDriveAccount(true, "ready", "session-only")];
        clickPage(sessionWindow, "onlineAccountsFilesOpen");
        const sessionDialog = control(sessionWindow, "onlineAccountsICloudDriveDialog");
        tryCompare(sessionDialog, "opened", true);
        verify(!sessionDialog.savedPasswordAvailable);
        verify(!control(sessionWindow, "onlineAccountsICloudDriveAction").enabled,
            "A session-only reconnect must still require the primary password");
        sessionDialog.close();
    }
    function test_iCloudDriveConnectedCardUsesScopedActionsAndLocalForgetCopy() {
        const window = make();
        window.page.serviceModelVersion = 5;
        window.page.icloudDriveAvailable = true;
        window.page.accounts = [iCloudDriveAccount(true)];
        compare(control(window, "onlineAccountsFilesOpen").text, "Reconnect iCloud Drive");
        compare(control(window, "onlineAccountsFilesCheck").text, "Check Drive session");
        verify(control(window, "onlineAccountsFilesCapabilities").text.indexOf("service/session validation only") >= 0);
        clickPage(window, "onlineAccountsFilesCheck");
        compare(filesCheckSpy.count, 1);
        compare(filesCheckSpy.signalArguments[0][0], "icloud");

        clickPage(window, "onlineAccountsFilesDisconnect");
        const disconnect = control(window, "onlineAccountsServiceDisconnectDialog");
        tryCompare(disconnect, "opened", true);
        verify(textChildContaining(disconnect.contentItem, "forgets only HyprShelld's local") !== null);
        verify(textChildContaining(disconnect.contentItem, "independent Calendar and Email") !== null);
        mouseClick(control(window, "onlineAccountsServiceDisconnectConfirm"));
        compare(filesDisconnectSpy.count, 1);
        compare(filesDisconnectSpy.signalArguments[0][0], "icloud");
    }
    function test_iCloudDriveDialogCompactAndMirrored_data() {
        return [{tag: "ltr", rtl: false}, {tag: "rtl", rtl: true}];
    }
    function test_iCloudDriveDialogCompactAndMirrored(data) {
        const window = createTemporaryObject(iCloudDriveDialogHarness, testCase);
        verify(window !== null);
        const dialog = window.dialog;
        dialog.available = true;
        dialog.mirrorLayout = data.rtl;
        dialog.openFor("");
        tryCompare(dialog, "opened", true);
        verify(dialog.width <= window.width);
        verify(dialog.height <= window.height);
        const scroll = control(window, "onlineAccountsICloudDriveScroll");
        const identifier = control(window, "onlineAccountsICloudDriveAppleId");
        const password = control(window, "onlineAccountsICloudDrivePrimaryPassword");
        const cancel = control(window, "onlineAccountsICloudDriveCancel");
        const action = control(window, "onlineAccountsICloudDriveAction");
        compare(scroll.LayoutMirroring.enabled, data.rtl);
        verify(scroll.contentItem.contentWidth <= scroll.availableWidth + 1,
            "iCloud Drive content must not overflow horizontally");
        verify(identifier.width <= scroll.availableWidth + 1);
        verify(password.width <= scroll.availableWidth + 1);
        focusAndVerifyVisible(window, scroll,
            control(window, "onlineAccountsICloudDriveRetainPassword"));
        focusAndVerifyVisible(window, scroll, identifier);
        for (const item of [cancel, action]) {
            verify(item.height >= 44);
            const point = item.mapToItem(window.contentItem, 0, 0);
            verify(point.x >= -1 && point.x + item.width <= window.width + 1);
            verify(point.y >= -1 && point.y + item.height <= window.height + 1);
        }
        dialog.close();
    }
    function test_registeredConsentCompactAndMirrored_data() {
        return [{tag: "ltr", rtl: false}, {tag: "rtl", rtl: true}];
    }
    function test_registeredConsentCompactAndMirrored(data) {
        const window = make(); window.page.serviceModelVersion = 3;
        window.page.LayoutMirroring.enabled = data.rtl; window.page.LayoutMirroring.childrenInherit = true;
        window.page.accounts = [registeredAccount("google", "email")];
        clickPage(window, "onlineAccountsEmailConnect");
        const dialog = control(window, "onlineAccountsServiceAuthorizationDialog"); tryCompare(dialog, "opened", true);
        verify(dialog.width <= window.width); verify(dialog.height <= window.height);
        const action = control(window, "onlineAccountsServiceAuthorizationContinue");
        verify(action.height >= 44); verify(action.enabled);
        const point = action.mapToItem(window.contentItem, 0, 0);
        verify(point.x >= -1 && point.x + action.width <= window.width + 1);
        verify(point.y >= -1 && point.y + action.height <= window.height + 1);
        verify(dialog.contentItem.contentItem.contentWidth <= dialog.contentItem.availableWidth + 1);
    }
    function test_serviceCardsResponsiveAndContained_data() {
        return [{tag: "ltr", rtl: false}, {tag: "rtl", rtl: true}];
    }
    function test_serviceCardsResponsiveAndContained(data) {
        const window = make(); window.page.serviceModelVersion = 2; window.page.accounts = [standardsAccount("mailbox", true)];
        window.page.LayoutMirroring.enabled = data.rtl; window.page.LayoutMirroring.childrenInherit = true;
        const grid = control(window, "onlineAccountsServicesGrid");
        const calendars = control(window, "onlineAccountsCalendars");
        const email = control(window, "onlineAccountsEmailService");
        const files = control(window, "onlineAccountsFilesService");
        const security = control(window, "onlineAccountsSecurity");
        compare(grid.columns, 1);
        for (const card of [calendars, email, files, security]) {
            verify(card.width <= grid.width + 1);
            const point = card.mapToItem(window.page, 0, 0);
            verify(point.x >= -1, card.objectName + " left containment");
            verify(point.x + card.width <= window.page.width + 1, card.objectName + " right containment");
        }
        window.width = 720;
        tryCompare(grid, "columns", 2);
        tryVerify(() => Math.abs((email.y + email.height / 2)
            - (files.y + files.height / 2)) < 1);
        verify(Math.min(email.y, files.y) >= calendars.y + calendars.height - 1);
        verify(security.y >= Math.max(email.y + email.height,
            files.y + files.height) - 1);
        for (const card of [calendars, email, files, security])
            verify(card.width > 0);
        verify(Math.abs(email.width - files.width) < 2);
        verify(calendars.width > email.width);
        verify(security.width > files.width);
    }
    function test_mailPresetSubmissionUsesTypedSignalAndClearsSecrets() {
        const window = make(); window.page.serviceModelVersion = 2; window.page.accounts = [standardsAccount()];
        clickPage(window, "onlineAccountsEmailConnect");
        const dialog = control(window, "onlineAccountsMailDialog"); tryCompare(dialog, "opened", true);
        const incomingHost = control(window, "onlineAccountsIncomingHost");
        const incomingPort = control(window, "onlineAccountsIncomingPort");
        const incomingSecurity = control(window, "onlineAccountsIncomingSecurity");
        const incomingLogin = control(window, "onlineAccountsIncomingLogin");
        const incomingPassword = control(window, "onlineAccountsIncomingPassword");
        const outgoingHost = control(window, "onlineAccountsOutgoingHost");
        const outgoingPort = control(window, "onlineAccountsOutgoingPort");
        const outgoingSecurity = control(window, "onlineAccountsOutgoingSecurity");
        const separate = control(window, "onlineAccountsSeparateOutgoing");
        const outgoingLogin = control(window, "onlineAccountsOutgoingLogin");
        const outgoingPassword = control(window, "onlineAccountsOutgoingPassword");
        compare(incomingHost.text, "imap.mailbox.org"); compare(incomingPort.text, "993");
        compare(incomingSecurity.securityValue, "implicit-tls");
        compare(outgoingHost.text, "smtp.mailbox.org"); compare(outgoingPort.text, "465");
        compare(outgoingSecurity.securityValue, "implicit-tls");
        verify(incomingHost.readOnly); verify(outgoingHost.readOnly);
        compare(incomingLogin.text, "sample@example.invalid");
        compare(incomingPassword.echoMode, TextInput.Password);
        compare(outgoingPassword.echoMode, TextInput.Password);
        incomingPassword.text = "synthetic-incoming-secret";
        separate.checked = true;
        outgoingLogin.text = "smtp-user@example.invalid";
        outgoingPassword.text = "synthetic-outgoing-secret";
        const submit = control(window, "onlineAccountsMailConnect"); verify(submit.enabled);
        mouseClick(submit);
        compare(mailConnectSpy.count, 1);
        compare(Array.from(mailConnectSpy.signalArguments[0]), ["standards", "mailbox",
            "imap.mailbox.org", 993, "implicit-tls", "sample@example.invalid", "synthetic-incoming-secret",
            "smtp.mailbox.org", 465, "implicit-tls", "smtp-user@example.invalid", "synthetic-outgoing-secret"]);
        tryCompare(dialog, "opened", false);
        compare(incomingPassword.text, ""); compare(outgoingPassword.text, "");
    }
    function test_mailSecretsClearOnEveryDismissal_data() {
        return ["reject", "escape", "hide", "outage", "version", "account-loss"].map(tag => ({tag}));
    }
    function test_mailSecretsClearOnEveryDismissal(data) {
        const window = make(); window.page.serviceModelVersion = 2; window.page.accounts = [standardsAccount()];
        window.page.openEmail(window.page.accounts[0]);
        const dialog = control(window, "onlineAccountsMailDialog"); tryCompare(dialog, "opened", true);
        const incoming = control(window, "onlineAccountsIncomingPassword");
        const outgoing = control(window, "onlineAccountsOutgoingPassword");
        control(window, "onlineAccountsSeparateOutgoing").checked = true;
        incoming.text = "synthetic-incoming-secret"; outgoing.text = "synthetic-outgoing-secret";
        if (data.tag === "reject") dialog.reject();
        else if (data.tag === "escape") keyClick(Qt.Key_Escape);
        else if (data.tag === "hide") window.page.visible = false;
        else if (data.tag === "outage") window.page.serviceAvailable = false;
        else if (data.tag === "version") window.page.serviceModelVersion = 1;
        else window.page.accounts = [];
        tryCompare(dialog, "opened", false);
        compare(incoming.text, ""); compare(outgoing.text, ""); compare(mailConnectSpy.count, 0);
    }
    function test_webDavSubmissionUsesTypedSignalAndClearsSecret() {
        const window = make(); window.page.serviceModelVersion = 2; window.page.accounts = [standardsAccount()];
        clickPage(window, "onlineAccountsFilesOpen");
        const dialog = control(window, "onlineAccountsFilesDialog"); tryCompare(dialog, "opened", true);
        const rootField = control(window, "onlineAccountsWebDavRoot");
        const login = control(window, "onlineAccountsWebDavLogin");
        const password = control(window, "onlineAccountsWebDavPassword");
        compare(rootField.text, "https://dav.mailbox.org/servlet/webdav.infostore/Userstore/");
        verify(rootField.readOnly); compare(rootField.cursorPosition, 0);
        compare(login.text, "sample@example.invalid");
        compare(password.echoMode, TextInput.Password); password.text = "synthetic-webdav-secret";
        const submit = control(window, "onlineAccountsFilesConnect"); verify(submit.enabled);
        mouseClick(submit);
        compare(filesConnectSpy.count, 1);
        compare(Array.from(filesConnectSpy.signalArguments[0]), ["standards", "mailbox",
            "", "sample@example.invalid", "synthetic-webdav-secret"]);
        tryCompare(dialog, "opened", false); compare(password.text, "");
    }
    function test_nextcloudFilesExplicitlyReuseRetainedCredential() {
        const window = make(); window.page.serviceModelVersion = 2;
        window.page.accounts = [standardsAccount("nextcloud")];
        clickPage(window, "onlineAccountsFilesOpen");
        const dialog = control(window, "onlineAccountsFilesDialog"); tryCompare(dialog, "opened", true);
        verify(dialog.nextcloud);
        verify(!control(window, "onlineAccountsWebDavRoot").visible);
        verify(!control(window, "onlineAccountsWebDavLogin").visible);
        verify(!control(window, "onlineAccountsWebDavPassword").visible);
        compare(dialog.accountServer, "https://cloud.example.test/nextcloud");
        mouseClick(control(window, "onlineAccountsFilesConnect"));
        compare(filesConnectSpy.count, 1);
        compare(Array.from(filesConnectSpy.signalArguments[0]), ["standards", "nextcloud",
            "", "", ""]);
    }
    function test_notesPermissionIsIndependentAndRequiresReview() {
        const window = make();
        window.page.accounts = [account()];
        window.page.notesAccess = {enabled: false, revision: "a".repeat(64)};
        const action = control(window, "onlineAccountsNotesChange");
        verify(action.visible);
        compare(control(window, "onlineAccountsNotesStatus").text, "Off");
        verify(!action.enabled);
        window.page.notepaddEnabled = true;
        verify(action.enabled);
        clickPage(window, action.objectName);
        const dialog = control(window, "onlineAccountsNotesDialog");
        tryCompare(dialog, "opened", true);
        const disclosure = control(window, "onlineAccountsNotesDisclosure");
        for (const phrase of ["sample-user", "https://cloud.example.test/nextcloud", "delete notes",
                "offline use", "Scratch Pad", "app password", "broader access", "Files"])
            verify(disclosure.text.includes(phrase), phrase);
        tryVerify(() => control(window, "onlineAccountsNotesCancel").activeFocus);
        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "opened", false);
        compare(notesSpy.count, 0);
        clickPage(window, action.objectName);
        tryCompare(dialog, "opened", true);
        const confirm = control(window, "onlineAccountsNotesConfirm");
        mouseClick(confirm);
        tryCompare(dialog, "opened", false);
        confirm.clicked();
        compare(notesSpy.count, 1);
        compare(Array.from(notesSpy.signalArguments[0]), ["one", "a".repeat(64), true]);
        compare(control(window, "onlineAccountsNotesStatus").text, "Off");
        window.page.notesAccess = {enabled: true, revision: "b".repeat(64)};
        window.page.notepaddEnabled = false;
        verify(action.enabled);
        clickPage(window, action.objectName);
        tryCompare(dialog, "opened", true);
        for (const phrase of ["Keep Locally", "offline changes", "Remove Copies", "already sent"])
            verify(disclosure.text.includes(phrase), phrase);
        mouseClick(confirm);
        compare(Array.from(notesSpy.signalArguments[1]), ["one", "b".repeat(64), false]);
        compare(sharingSpy.count, 0);
        compare(filesConnectSpy.count, 0);
        compare(filesDisconnectSpy.count, 0);
    }
    function test_notesReviewInvalidatesOnAccountOrPermissionChanges_data() {
        return ["revision", "identity", "selection", "removal", "outage", "hide"].map(tag => ({tag}));
    }
    function test_notesReviewInvalidatesOnAccountOrPermissionChanges(data) {
        const window = make();
        window.page.accounts = [account(), account("two")];
        window.page.notesAccess = {enabled: true, revision: "a".repeat(64)};
        clickPage(window, "onlineAccountsNotesChange");
        const dialog = control(window, "onlineAccountsNotesDialog");
        tryCompare(dialog, "opened", true);
        if (data.tag === "revision") window.page.notesAccess = {enabled: true, revision: "b".repeat(64)};
        else if (data.tag === "identity") window.page.accounts = [Object.assign(account(), {identity: "other"})];
        else if (data.tag === "selection") window.page.selectedAccountId = "two";
        else if (data.tag === "removal") window.page.accounts = [account("one", "removal-pending")];
        else if (data.tag === "outage") window.page.serviceAvailable = false;
        else window.page.visible = false;
        tryCompare(dialog, "opened", false);
        control(window, "onlineAccountsNotesConfirm").clicked();
        compare(notesSpy.count, 0);
    }
    function test_fastmailNotesRequireCheckedMailPassword() {
        const window = make();
        window.page.serviceModelVersion = 6;
        window.page.notepaddEnabled = true;
        window.page.notesAccess = {enabled: false, revision: "a".repeat(64)};
        const card = control(window, "onlineAccountsNotes");
        const hint = control(window, "onlineAccountsFastmailNotesHint");
        for (const row of [fastmailAccount(), caldavAccount("fastmail"), registeredAccount("fastmail", "email", true),
                standardsAccount("fastmail", true)]) {
            window.page.accounts = [row];
            verify(!card.visible);
            verify(hint.visible);
        }
        const record = standardsAccount("fastmail", true);
        record.email.incoming.host = "imap.fastmail.com";
        record.email.incoming.authentication = "password";
        record.email.outgoing.host = "smtp.fastmail.com";
        record.email.incoming.loginName = "notes@example.test";
        record.services.email.activationState = "off";
        window.page.accounts = [record];
        verify(card.visible);
        verify(!hint.visible);
        const action = control(window, "onlineAccountsNotesChange");
        clickPage(window, action.objectName);
        const dialog = control(window, "onlineAccountsNotesDialog");
        tryCompare(dialog, "opened", true);
        const disclosure = control(window, "onlineAccountsNotesDisclosure");
        for (const phrase of ["notes@example.test", "imap.fastmail.com", "entire mailbox",
                "app password", "Notes folder", "publish", "stay unchanged"])
            verify(disclosure.text.includes(phrase), phrase);
        verify(!disclosure.text.includes("Nextcloud"));
        tryVerify(() => control(window, "onlineAccountsNotesCancel").activeFocus);
        const changed = JSON.parse(JSON.stringify(record));
        changed.email.incoming.loginName = "different@example.test";
        window.page.accounts = [changed];
        tryCompare(dialog, "opened", false);
        compare(notesSpy.count, 0);
        window.page.accounts = [record];
        clickPage(window, action.objectName);
        tryCompare(dialog, "opened", true);
        const confirm = control(window, "onlineAccountsNotesConfirm");
        mouseClick(confirm);
        compare(Array.from(notesSpy.signalArguments[0]), [record.id, "a".repeat(64), true]);
        tryCompare(dialog, "opened", false);
        window.page.notesAccess = {enabled: true, revision: "b".repeat(64)};
        verify(hint.visible);
        clickPage(window, "onlineAccountsEmailDisconnect");
        const disconnect = control(window, "onlineAccountsServiceDisconnectDialog");
        tryCompare(disconnect, "opened", true);
        verify(textChildContaining(disconnect.contentItem, "turns off Notes") !== null);
        disconnect.reject();
        tryCompare(disconnect, "opened", false);
        const blocked = JSON.parse(JSON.stringify(record));
        blocked.services.email.authorization = "reconnect-required";
        window.page.accounts = [blocked];
        window.page.notepaddEnabled = false;
        verify(action.enabled);
        clickPage(window, action.objectName);
        tryCompare(dialog, "opened", true);
        for (const phrase of ["Keep Locally", "Remove Copies", "Fastmail", "Email access stays unchanged"])
            verify(disclosure.text.includes(phrase), phrase);
        mouseClick(confirm);
        compare(Array.from(notesSpy.signalArguments[1]), [record.id, "b".repeat(64), false]);
        window.page.notesAccess = {enabled: false, revision: "c".repeat(64)};
        window.page.notepaddEnabled = true;
        verify(!action.enabled);
        compare(emailConsumerStateSpy.count + emailDisconnectSpy.count + mailConnectSpy.count, 0);
    }
    function test_notesRequireEligibleIdentityAndReportUnavailableState() {
        const window = make();
        const card = control(window, "onlineAccountsNotes");
        window.page.notesAccess = {enabled: true, revision: "a".repeat(64)};
        for (const row of [googleAccount(), caldavAccount("nextcloud"), fastmailAccount(), account("one", "removal-pending"),
                Object.assign(account(), {lastChecked: ""})]) {
            window.page.accounts = [row];
            verify(!card.visible);
        }
        window.page.notesAccess = {};
        window.page.accounts = [account()];
        verify(!card.visible);
        window.page.notesAccessError = "Could not check Notes access.";
        verify(card.visible);
        verify(!control(window, "onlineAccountsNotesChange").visible);
        verify(control(window, "onlineAccountsNotesReload").visible);
        window.page.notesAccess = {enabled: true, revision: "a".repeat(64)};
        window.page.notesAccessError = "Could not confirm the change.";
        verify(control(window, "onlineAccountsNotesError").visible);
        window.page.openAdd("one");
        const reconnect = control(window, "onlineAccountsAddDialog");
        tryCompare(reconnect, "opened", true);
        verify(control(window, "onlineAccountsAccessDisclosure").text.includes("Keep Locally"));
        reconnect.reject();
        tryCompare(reconnect, "opened", false);
        clickPage(window, "onlineAccountsRemove");
        const remove = control(window, "onlineAccountsRemoveDialog");
        tryCompare(remove, "opened", true);
        verify(textChildContaining(remove.contentItem, "Keep Locally") !== null);
        remove.reject();
        compare(notesSpy.count, 0);
    }
    function test_webDavSecretsClearOnEveryDismissal_data() {
        return ["reject", "escape", "hide", "outage", "version", "account-loss"].map(tag => ({tag}));
    }
    function test_webDavSecretsClearOnEveryDismissal(data) {
        const window = make(); window.page.serviceModelVersion = 2; window.page.accounts = [standardsAccount()];
        window.page.openFiles(window.page.accounts[0]);
        const dialog = control(window, "onlineAccountsFilesDialog"); tryCompare(dialog, "opened", true);
        const password = control(window, "onlineAccountsWebDavPassword"); password.text = "synthetic-webdav-secret";
        if (data.tag === "reject") dialog.reject();
        else if (data.tag === "escape") keyClick(Qt.Key_Escape);
        else if (data.tag === "hide") window.page.visible = false;
        else if (data.tag === "outage") window.page.serviceAvailable = false;
        else if (data.tag === "version") window.page.serviceModelVersion = 1;
        else window.page.accounts = [];
        tryCompare(dialog, "opened", false);
        compare(password.text, ""); compare(filesConnectSpy.count, 0);
    }
    function test_standardsCheckAndDisconnectAreServiceScoped() {
        const window = make(); window.page.serviceModelVersion = 2; window.page.accounts = [standardsAccount("mailbox", true)];
        clickPage(window, "onlineAccountsEmailCheck"); compare(emailCheckSpy.count, 1);
        compare(emailCheckSpy.signalArguments[0][0], "standards");
        clickPage(window, "onlineAccountsFilesCheck"); compare(filesCheckSpy.count, 1);
        compare(filesCheckSpy.signalArguments[0][0], "standards");

        clickPage(window, "onlineAccountsEmailDisconnect");
        const dialog = control(window, "onlineAccountsServiceDisconnectDialog"); tryCompare(dialog, "opened", true);
        compare(dialog.kind, "email"); tryVerify(() => control(window, "onlineAccountsServiceDisconnectCancel").activeFocus);
        keyClick(Qt.Key_Escape); tryCompare(dialog, "opened", false); compare(emailDisconnectSpy.count, 0);
        clickPage(window, "onlineAccountsEmailDisconnect"); tryCompare(dialog, "opened", true);
        mouseClick(control(window, "onlineAccountsServiceDisconnectConfirm"));
        compare(emailDisconnectSpy.count, 1); compare(emailDisconnectSpy.signalArguments[0][0], "standards");
        compare(filesDisconnectSpy.count, 0);

        clickPage(window, "onlineAccountsFilesDisconnect"); tryCompare(dialog, "opened", true);
        compare(dialog.kind, "files"); mouseClick(control(window, "onlineAccountsServiceDisconnectConfirm"));
        compare(filesDisconnectSpy.count, 1); compare(filesDisconnectSpy.signalArguments[0][0], "standards");
    }
    function test_emaildPolicyIsExplicitTruthfulAndServiceScoped() {
        const window = make();
        window.page.serviceModelVersion = 6;
        window.page.accounts = [emaildAccount()];

        const policy = control(window, "onlineAccountsEmaildPolicy");
        verify(policy.visible);
        verify(policy.text.indexOf("off by default") >= 0);
        verify(policy.text.indexOf("metadata not requested") >= 0);
        compare(control(window, "onlineAccountsEmaildBackground").visible, false);
        compare(control(window, "onlineAccountsEmaildPause").visible, false);
        compare(control(window, "onlineAccountsEmaildRemove").visible, false);
        clickPage(window, "onlineAccountsEmaildEnable");
        compare(emailConsumerStateSpy.count, 1);
        compare(Array.from(emailConsumerStateSpy.signalArguments[0]), ["registered", "active", false]);

        window.page.accounts = [emaildAccount("active", true)];
        tryVerify(() => policy.text.indexOf("background operation allowed") >= 0);
        verify(window.page.emailServiceSummary(window.page.selectedAccount,
            window.page.selectedEmailService).indexOf("Sync all") >= 0);
        const imap = standardsAccount("mailbox", true);
        const imapService = Object.assign({}, imap.services.email, {
            activationState: "active", consumerAdapter: "imap-smtp", backgroundEnabled: true
        });
        verify(window.page.emailServiceSummary(imap, imapService).indexOf("Sync inbox") >= 0);
        imapService.backgroundEnabled = false;
        verify(window.page.emailServiceSummary(imap, imapService).indexOf("cancels") >= 0);
        verify(policy.text.indexOf("generation") < 0);
        const background = control(window, "onlineAccountsEmaildBackground");
        verify(background.visible); verify(background.checked);
        clickPage(window, "onlineAccountsEmaildBackground");
        compare(emailConsumerStateSpy.count, 2);
        compare(Array.from(emailConsumerStateSpy.signalArguments[1]), ["registered", "active", false]);
        clickPage(window, "onlineAccountsEmaildPause");
        compare(emailConsumerStateSpy.count, 3);
        compare(Array.from(emailConsumerStateSpy.signalArguments[2]), ["registered", "paused", false]);

        window.page.accounts = [emaildAccount("paused")];
        tryVerify(() => policy.text.indexOf("paused") >= 0);
        compare(control(window, "onlineAccountsEmaildBackground").visible, false);
        clickPage(window, "onlineAccountsEmaildRemove");
        compare(emailConsumerStateSpy.count, 4);
        compare(Array.from(emailConsumerStateSpy.signalArguments[3]), ["registered", "off", false]);
    }
    function test_emaildComponentAuthorityGatesAllLifecycleActions() {
        const window = make();
        window.page.serviceModelVersion = 6;
        window.page.emaildComponentEnabled = false;
        window.page.accounts = [emaildAccount()];

        const policy = control(window, "onlineAccountsEmaildPolicy");
        verify(policy.text.indexOf("component off") >= 0);
        verify(policy.text.indexOf("Components") >= 0);
        const enable = control(window, "onlineAccountsEmaildEnable");
        verify(enable.visible); verify(!enable.enabled);
        enable.clicked();
        compare(emailConsumerStateSpy.count, 0);

        window.page.accounts = [emaildAccount("active", true)];
        const background = control(window, "onlineAccountsEmaildBackground");
        verify(background.visible); verify(!background.enabled);
        const pause = control(window, "onlineAccountsEmaildPause");
        const remove = control(window, "onlineAccountsEmaildRemove");
        verify(pause.visible); verify(!pause.enabled);
        verify(remove.visible); verify(!remove.enabled);
        pause.clicked();
        compare(emailConsumerStateSpy.count, 0);

        window.page.accounts = [emaildAccount("off-retained")];
        tryVerify(() => remove.visible);
        compare(remove.text, "Retry safe removal");
        verify(control(window, "onlineAccountsEmaildEnable").visible);
        verify(!control(window, "onlineAccountsEmaildEnable").enabled);
        verify(!remove.enabled);

        window.page.emaildComponentAvailable = false;
        verify(policy.text.indexOf("status unavailable") >= 0);
    }
    function test_serviceDisconnectClosesWhenAccountOrCapabilityDisappears_data() {
        return [{tag: "account", reason: "account"}, {tag: "service", reason: "service"},
            {tag: "version", reason: "version"}, {tag: "removal", reason: "removal"}];
    }
    function test_serviceDisconnectClosesWhenAccountOrCapabilityDisappears(data) {
        const window = make(); window.page.serviceModelVersion = 2; window.page.accounts = [standardsAccount("mailbox", true)];
        clickPage(window, "onlineAccountsEmailDisconnect");
        const dialog = control(window, "onlineAccountsServiceDisconnectDialog"); tryCompare(dialog, "opened", true);
        if (data.reason === "account") window.page.accounts = [];
        else if (data.reason === "service") window.page.serviceAvailable = false;
        else if (data.reason === "version") window.page.serviceModelVersion = 1;
        else {
            const pending = standardsAccount("mailbox", true); pending.removalPending = true; window.page.accounts = [pending];
        }
        tryCompare(dialog, "opened", false);
        control(window, "onlineAccountsServiceDisconnectConfirm").clicked();
        compare(emailDisconnectSpy.count, 0); compare(filesDisconnectSpy.count, 0);
    }
    function test_standardsDialogsStayContainedInCompactLayouts_data() {
        return [{tag: "mail-ltr", kind: "mail", rtl: false}, {tag: "mail-rtl", kind: "mail", rtl: true},
            {tag: "files-ltr", kind: "files", rtl: false}, {tag: "files-rtl", kind: "files", rtl: true}];
    }
    function test_standardsDialogsStayContainedInCompactLayouts(data) {
        const window = make(); window.page.serviceModelVersion = 2; window.page.accounts = [standardsAccount()];
        window.page.LayoutMirroring.enabled = data.rtl; window.page.LayoutMirroring.childrenInherit = true;
        if (data.kind === "mail") window.page.openEmail(window.page.accounts[0]);
        else window.page.openFiles(window.page.accounts[0]);
        const dialog = control(window, data.kind === "mail" ? "onlineAccountsMailDialog" : "onlineAccountsFilesDialog");
        tryCompare(dialog, "opened", true);
        verify(dialog.width <= window.width); verify(dialog.height <= window.height);
        const submit = control(window, data.kind === "mail" ? "onlineAccountsMailConnect" : "onlineAccountsFilesConnect");
        verify(submit.height >= 44);
        const point = submit.mapToItem(window.contentItem, 0, 0);
        verify(point.x >= -1 && point.x + submit.width <= window.width + 1, "Footer action must stay inside the window");
        verify(point.y >= -1 && point.y + submit.height <= window.height + 1, "Footer action must stay inside the window");
        const content = dialog.contentItem;
        verify(content.contentItem.contentWidth <= content.availableWidth + 1,
            "Dialog fields must not create horizontal overflow in compact or RTL layouts");
        if (data.kind === "mail") {
            control(window, "onlineAccountsSeparateOutgoing").checked = true;
            verify(waitForPolish(window));
            focusAndVerifyVisible(window, content,
                control(window, "onlineAccountsOutgoingPassword"));
            focusAndVerifyVisible(window, content,
                control(window, "onlineAccountsIncomingLogin"));
        } else {
            focusAndVerifyVisible(window, content,
                control(window, "onlineAccountsWebDavPassword"));
            focusAndVerifyVisible(window, content,
                control(window, "onlineAccountsWebDavRoot"));
        }
    }
    function test_addChooserRoutesStandardsServicesToDedicatedDialogs() {
        const window = make(); window.page.serviceModelVersion = 2;
        window.page.openAdd("");
        const addDialog = control(window, "onlineAccountsAddDialog"); tryCompare(addDialog, "opened", true);
        const picker = control(window, "onlineAccountsProvider"); picker.currentIndex = 6;
        tryCompare(addDialog, "selectedKind", "email");
        compare(control(window, "onlineAccountsReview").text, "Set up email");
        mouseClick(control(window, "onlineAccountsReview"));
        tryCompare(addDialog, "opened", false);
        const mailDialog = control(window, "onlineAccountsMailDialog"); tryCompare(mailDialog, "opened", true);
        compare(mailDialog.provider, "mailbox"); compare(mailDialog.accountId, "");
        mailDialog.reject(); tryCompare(mailDialog, "opened", false);

        const filesWindow = make(); filesWindow.page.serviceModelVersion = 2;
        filesWindow.page.openAdd("");
        const filesAddDialog = control(filesWindow, "onlineAccountsAddDialog");
        tryCompare(filesAddDialog, "opened", true);
        const filesPicker = control(filesWindow, "onlineAccountsProvider"); filesPicker.currentIndex = 6;
        tryCompare(filesPicker, "currentProvider", "mailbox");
        tryVerify(() => visualChild(filesAddDialog.contentItem, "onlineAccountsKind-files") !== null,
            1000, "Mailbox service choices must be instantiated after opening the chooser");
        const filesKind = visualChild(filesAddDialog.contentItem, "onlineAccountsKind-files");
        const addScroll = control(filesWindow, "onlineAccountsAddScroll");
        wait(100);
        filesKind.forceActiveFocus();
        tryCompare(filesKind, "activeFocus", true);
        wait(100);
        const point = filesKind.mapToItem(addScroll, filesKind.width / 2, filesKind.height / 2);
        verify(point.y >= 0 && point.y < addScroll.height,
            "The focused Files choice must scroll into the chooser viewport: y=" + point.y
            + ", viewportHeight=" + addScroll.height + ", contentY=" + addScroll.contentItem.contentY
            + ", contentHeight=" + addScroll.contentItem.contentHeight
            + ", flickHeight=" + addScroll.contentItem.height + ", availableHeight=" + addScroll.availableHeight);
        mouseClick(filesKind);
        tryCompare(filesAddDialog, "selectedKind", "files");
        compare(control(filesWindow, "onlineAccountsReview").text, "Set up files");
        mouseClick(control(filesWindow, "onlineAccountsReview"));
        tryCompare(filesAddDialog, "opened", false);
        const filesDialog = control(filesWindow, "onlineAccountsFilesDialog"); tryCompare(filesDialog, "opened", true);
        compare(filesDialog.provider, "mailbox"); compare(filesDialog.accountId, "");
    }
    function test_fastmailPickerDescribesBothConnectionMethods() {
        const window = make();
        window.page.serviceModelVersion = 2;
        window.page.fastmailAvailable = true; window.page.caldavAvailable = true;
        window.page.openAdd("");
        const method = visualChild(control(window, "onlineAccountsProvider"), "accountProviderMethod-fastmail");
        verify(method !== null);
        compare(method.text, "Account, calendar, email or files");
        window.page.serviceModelVersion = 1;
        compare(method.text, "Account or calendar");
        window.page.fastmailAvailable = false;
        compare(method.text, "Calendar app password");
        window.page.fastmailAvailable = true; window.page.caldavAvailable = false;
        compare(method.text, "Account sign-in");
    }
    function test_providerCardsHaveAssetsAndKeyboardNavigation_data() {
        return [{tag: "ltr", rtl: false}, {tag: "rtl", rtl: true}];
    }
    function test_providerCardsHaveAssetsAndKeyboardNavigation(data) {
        const window = make(); window.page.caldavAvailable = true;
        window.page.LayoutMirroring.enabled = data.rtl; window.page.LayoutMirroring.childrenInherit = true;
        window.page.openAdd(""); const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        const picker = control(window, "onlineAccountsProvider"); tryVerify(() => picker.activeFocus);
        compare(picker.providers.length, 12);
        for (const provider of ["nextcloud", "google", "microsoft", "fastmail", "icloud"]) {
            const card = visualChild(picker, "accountProviderChoice-" + provider); verify(card !== null, provider);
            const image = visualChild(card, "accountProviderImage"); verify(image !== null);
            tryCompare(image, "status", Image.Ready);
            verify(card.height >= 44); verify(card.width <= picker.width);
        }
        keyClick(Qt.Key_End); compare(picker.currentProvider, "proton");
        const target = visualChild(picker, "accountProviderChoice-proton"); verify(target !== null);
        tryVerify(() => target.activeFocus);
        const scroll = control(window, "onlineAccountsAddScroll");
        tryVerify(() => { const p = target.mapToItem(scroll, 0, 0); return p.y >= 0 && p.y + target.height <= scroll.height; });
        compare(addSpy.count, 0); compare(caldavAddSpy.count, 0);
        keyClick(Qt.Key_Home); compare(picker.currentProvider, "nextcloud");
        keyClick(data.rtl ? Qt.Key_Left : Qt.Key_Right); compare(picker.currentProvider, "google");
        mouseClick(control(window, "onlineAccountsAddCancel")); tryCompare(dialog, "opened", false);
    }
    function test_calendarPresetsMaskAndClearCredentials_data() {
        return [{tag: "fastmail", index: 3, provider: "fastmail"}, {tag: "icloud", index: 4, provider: "icloud"},
            {tag: "yahoo", index: 5, provider: "yahoo"}, {tag: "caldav", index: 9, provider: "caldav"}];
    }
    function test_calendarPresetsMaskAndClearCredentials(data) {
        const window = make(); window.page.caldavAvailable = true; window.page.openAdd("");
        const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        reviewProvider(window, data.index);
        const login = control(window, "onlineAccountsCalDavLogin"); const password = control(window, "onlineAccountsCalDavPassword");
        compare(password.echoMode, TextInput.Password);
        verify(control(window, "onlineAccountsAppPasswordHelp").text.indexOf("Do not enter your main account password") >= 0);
        const disclosure = control(window, "onlineAccountsAccessDisclosure").text;
        verify(disclosure.indexOf("may authorize broader account access") >= 0);
        verify(disclosure.indexOf("services beyond calendars") >= 0);
        verify(disclosure.indexOf("uses it only to check the calendar principal") >= 0);
        compare(control(window, "onlineAccountsServerInput").visible, data.provider === "caldav");
        verify(!control(window, "onlineAccountsContinue").enabled);
        login.text = " sample@example.invalid "; password.text = "synthetic-app-password";
        if (data.provider === "caldav") control(window, "onlineAccountsServerInput").text = " https://calendar.example.test/dav ";
        verify(control(window, "onlineAccountsContinue").enabled);
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(caldavAddSpy.count, 1);
        compare(Array.from(caldavAddSpy.signalArguments[0]), [data.provider, data.provider === "caldav" ? "https://calendar.example.test/dav" : "",
            "sample@example.invalid", "synthetic-app-password", ""]);
        compare(login.text, ""); compare(password.text, "");
        compare(fastmailAddSpy.count, 0); compare(addSpy.count, 0); tryCompare(dialog, "opened", false);
    }
    function test_calendarCredentialsClearOnEveryDismissal_data() {
        return ["cancel", "escape", "back", "hide", "outage"].map(tag => ({tag}));
    }
    function test_calendarCredentialsClearOnEveryDismissal(data) {
        const window = make(); window.page.caldavAvailable = true; window.page.openAdd("");
        const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        reviewProvider(window, 4);
        const login = control(window, "onlineAccountsCalDavLogin"); const password = control(window, "onlineAccountsCalDavPassword");
        login.text = "sample@example.invalid"; password.text = "synthetic-app-password";
        if (data.tag === "cancel") mouseClick(control(window, "onlineAccountsAddCancel"));
        else if (data.tag === "escape") keyClick(Qt.Key_Escape);
        else if (data.tag === "back") mouseClick(control(window, "onlineAccountsAddBack"));
        else if (data.tag === "hide") window.page.visible = false;
        else window.page.serviceAvailable = false;
        tryCompare(password, "text", ""); compare(login.text, ""); compare(caldavAddSpy.count, 0);
        if (data.tag === "back") { verify(!dialog.reviewing); verify(dialog.opened); }
        else tryCompare(dialog, "opened", false);
    }
    function test_calendarUnavailableAndCapabilityLossNeverSubmit() {
        const window = make(); window.page.openAdd("");
        const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        reviewProvider(window, 4);
        verify(control(window, "onlineAccountsCalDavUnavailable").visible);
        control(window, "onlineAccountsCalDavLogin").text = "sample@example.invalid";
        control(window, "onlineAccountsCalDavPassword").text = "synthetic-app-password";
        const submit = control(window, "onlineAccountsContinue"); verify(!submit.enabled); submit.clicked(); compare(caldavAddSpy.count, 0);
        window.page.caldavAvailable = true; verify(submit.enabled);
        window.page.caldavAvailable = false; verify(!submit.enabled); submit.clicked(); compare(caldavAddSpy.count, 0);
    }
    function test_calendarOnlyReconnectAndCheckNeverUseOAuth() {
        const window = make(); window.page.caldavAvailable = true; window.page.accounts = [caldavAccount("fastmail")];
        verify(!control(window, "onlineAccountsCheck").visible);
        verify(control(window, "onlineAccountsCalendarCheck").visible);
        clickPage(window, "onlineAccountsCalendarCheck"); compare(calendarsCheckSpy.signalArguments[0][0], "calendar"); compare(checkSpy.count, 0);
        window.page.openAdd("calendar"); const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        verify(dialog.caldav); verify(!control(window, "onlineAccountsProvider").visible);
        verify(!control(window, "onlineAccountsFastmailAccountMode").visible);
        control(window, "onlineAccountsCalDavLogin").text = "sample@example.invalid";
        control(window, "onlineAccountsCalDavPassword").text = "synthetic-app-password";
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(Array.from(caldavAddSpy.signalArguments[0]), ["fastmail", "", "sample@example.invalid", "synthetic-app-password", "calendar"]);
        compare(fastmailAddSpy.count, 0);
    }
    function test_calendarAttachmentUsesRetainedNextcloudOrSeparateFastmailPassword() {
        const window = make(); window.page.caldavAvailable = true; window.page.accounts = [account()];
        clickPage(window, "onlineAccountsCalendarConnect"); compare(Array.from(calendarsConnectSpy.signalArguments[0]), ["one", "", ""]);
        window.page.accounts = [fastmailAccount()]; clickPage(window, "onlineAccountsCalendarConnect");
        const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        compare(dialog.calendarAccountId, "fastmail"); verify(dialog.reviewing); verify(dialog.caldav);
        control(window, "onlineAccountsCalDavLogin").text = "sample@example.invalid";
        control(window, "onlineAccountsCalDavPassword").text = "synthetic-calendar-password";
        mouseClick(control(window, "onlineAccountsContinue"));
        compare(Array.from(calendarsConnectSpy.signalArguments[1]), ["fastmail", "sample@example.invalid", "synthetic-calendar-password"]);
        compare(fastmailAddSpy.count, 0); compare(caldavAddSpy.count, 0);
    }
    function test_calendarSummaryNeverClaimsEventSynchronization() {
        const window = make(); window.page.accounts = [caldavAccount()];
        const summary = control(window, "onlineAccountsCalendarSummary");
        verify(summary.visible); verify(summary.text.indexOf("1 calendar") >= 0);
        verify(summary.text.indexOf("Sharing is separate from connection validation") >= 0);
        verify(control(window, "onlineAccountsCalendarStatus").text.indexOf("Connected") >= 0);
        window.page.accounts = [googleAccount()];
        verify(!control(window, "onlineAccountsCalendarConnect").visible);
        verify(!control(window, "onlineAccountsCalendarCheck").visible);
        compare(control(window, "onlineAccountsCalendarStatus").text, "Unavailable in this build");
    }
    function test_fastmailAttachedCalendarExplainsSeparateRevocation() {
        const window = make();
        const identity = fastmailAccount();
        window.page.accounts = [identity];
        const management = control(window, "onlineAccountsAccessManagement");
        verify(management.text.indexOf("connected apps") >= 0);
        verify(management.text.indexOf("separately revoke") < 0);
        window.page.accounts = [Object.assign({}, identity, {calendar: caldavAccount().calendar})];
        verify(management.text.indexOf("connected apps") >= 0);
        verify(management.text.indexOf("separately revoke the calendar app password") >= 0);
        window.page.accounts = [caldavAccount("fastmail")];
        verify(management.text.indexOf("Revoke the app password") >= 0);
        verify(management.text.indexOf("connected apps") < 0);
    }
    function test_calendarHelpAndPrincipalLabelsAreProviderSpecific() {
        const window = make(); window.page.caldavAvailable = true; window.page.accounts = [caldavAccount("fastmail")];
        verify(control(window, "onlineAccountsIdentity").text.indexOf("Calendar principal:") === 0);
        verify(control(window, "onlineAccountsIdentity").text.indexOf("personal account ID") < 0);
        compare(window.page.calendarStatusText("vault-locked"), "Keyring locked · unlock to check calendars");
        for (const entry of [[4, "https://support.apple.com/en-us/102654"],
            [5, "https://help.yahoo.com/kb/technical-support/generate-password-access-yahoo-mail-sln15241.html"],
            [3, "https://www.fastmail.help/hc/en-us/articles/360058752854-App-passwords"], [9, ""]]) {
            window.page.openAdd(""); const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
            reviewProvider(window, entry[0]);
            const help = control(window, "onlineAccountsAppPasswordHelpLink");
            compare(help.helpUrl, entry[1]); compare(help.visible, entry[1].length > 0);
            // Do not activate external help from this isolated test.
            mouseClick(control(window, "onlineAccountsAddCancel")); tryCompare(dialog, "opened", false);
        }
    }
    function test_compactCalendarFieldsAndFooterStayReachable_data() {
        return [{tag: "light-ltr", mode: "light", rtl: false}, {tag: "dark-ltr", mode: "dark", rtl: false},
            {tag: "light-rtl", mode: "light", rtl: true}, {tag: "dark-rtl", mode: "dark", rtl: true}];
    }
    function test_compactCalendarFieldsAndFooterStayReachable(data) {
        ShellTheme.previewMode = data.mode;
        const window = make(); window.page.caldavAvailable = true;
        window.page.LayoutMirroring.enabled = data.rtl; window.page.LayoutMirroring.childrenInherit = true;
        window.page.openAdd(""); const dialog = control(window, "onlineAccountsAddDialog"); tryCompare(dialog, "opened", true);
        reviewProvider(window, 4);
        const scroll = control(window, "onlineAccountsAddScroll"); const password = control(window, "onlineAccountsCalDavPassword");
        const login = control(window, "onlineAccountsCalDavLogin"); tryVerify(() => login.activeFocus);
        login.text = "sample@example.invalid"; keyClick(Qt.Key_Tab); tryVerify(() => password.activeFocus);
        tryVerify(() => { const p = password.mapToItem(scroll, 0, 0); return p.y >= 0 && p.y + password.height <= scroll.height; });
        verify(scroll.contentItem.contentWidth <= scroll.availableWidth + 1);
        password.text = "synthetic-app-password";
        for (const name of ["onlineAccountsAddCancel", "onlineAccountsAddBack", "onlineAccountsContinue"]) {
            const item = control(window, name); verify(item.height >= 44); verify(item.visible);
            const p = item.mapToItem(window.contentItem, 0, 0);
            verify(p.x >= 0 && p.x + item.width <= window.width, name + " horizontal containment");
            verify(p.y >= 0 && p.y + item.height <= window.height, name + " vertical containment");
        }
    }
    function test_sharingDefaultsOffAndRequiresExplicitConfirmation() {
        const window = make(); window.page.accounts = [caldavAccount()];
        verify(!control(window, "onlineAccountsSharingEnable").enabled);
        window.page.calendarSharingAvailable = true;
        clickPage(window, "onlineAccountsSharingEnable");
        const dialog = control(window, "onlineAccountsSharingDialog");
        tryCompare(dialog, "opened", true);
        compare(sharingSpy.count, 0);
        const disclosure = control(window, "onlineAccountsSharingDisclosure").text;
        for (const text of ["personal event data", "running as your user", "not encrypted", "offline changes", "Disabling Calendard"])
            verify(disclosure.indexOf(text) >= 0, text);
        tryVerify(() => control(window, "onlineAccountsSharingCancel").activeFocus);
        mouseClick(control(window, "onlineAccountsSharingCancel"));
        tryCompare(dialog, "opened", false);
        compare(sharingSpy.count, 0);
        clickPage(window, "onlineAccountsSharingEnable"); tryCompare(dialog, "opened", true);
        keyClick(Qt.Key_Escape); tryCompare(dialog, "opened", false);
        compare(sharingSpy.count, 0);
        clickPage(window, "onlineAccountsSharingEnable"); tryCompare(dialog, "opened", true);
        const confirm = control(window, "onlineAccountsSharingConfirm");
        mouseClick(confirm);
        compare(sharingSpy.count, 1);
        compare(Array.from(sharingSpy.signalArguments[0]), ["calendar", true]);
        confirm.clicked();
        compare(sharingSpy.count, 1);
    }
    function test_sharingStorageFailureIsVisibleAndInert() {
        const window = make();
        window.page.caldavAvailable = true;
        const unavailable = caldavAccount();
        unavailable.calendarSharing = {enabled: true, status: "unavailable", errorCode: "storage-error"};
        unavailable.services.calendar = service({providerCapability: "available", implementation: "implemented",
            readiness: "ready", authorization: "authorized", validation: "blocked",
            connectionErrorCode: "storage-error", consumerEnabled: true, consumerState: "unavailable",
            syncHealth: "blocked", consumerErrorCode: "storage-error"});
        window.page.accounts = [unavailable];

        const status = control(window, "onlineAccountsSharingStatus").text;
        verify(status.indexOf("local state could not be secured") >= 0);
        verify(status.indexOf("account remains visible") >= 0);
        verify(status.indexOf("storage is repaired") >= 0);
        compare(control(window, "onlineAccountsCalendars").statusTone, "warning");
        const enable = control(window, "onlineAccountsSharingEnable");
        const pause = control(window, "onlineAccountsSharingPause");
        verify(!enable.visible); verify(!enable.enabled);
        verify(!pause.visible); verify(!pause.enabled);
        enable.clicked(); pause.clicked();
        compare(sharingSpy.count, 0);

        const check = control(window, "onlineAccountsCalendarCheck");
        verify(check.visible); verify(check.enabled);
        clickPage(window, "onlineAccountsCalendarCheck");
        compare(calendarsCheckSpy.count, 1);
        compare(calendarsCheckSpy.signalArguments[0][0], "calendar");
    }
    function test_staleSharingConfirmationCannotSubmit_data() {
        return ["busy", "service", "capability", "removed", "removal", "grant"].map(reason => ({tag: reason, reason}));
    }
    function test_staleSharingConfirmationCannotSubmit(data) {
        const window = make(); window.page.accounts = [caldavAccount()]; window.page.calendarSharingAvailable = true;
        window.page.openSharing(true);
        const dialog = control(window, "onlineAccountsSharingDialog"); tryCompare(dialog, "opened", true);
        if (data.reason === "busy") window.page.busy = true;
        else if (data.reason === "service") window.page.serviceAvailable = false;
        else if (data.reason === "capability") window.page.calendarSharingAvailable = false;
        else if (data.reason === "removed") window.page.accounts = [];
        else if (data.reason === "removal") window.page.accounts = [Object.assign(caldavAccount(), {removalPending: true})];
        else window.page.accounts = [Object.assign(caldavAccount(), {identity: "changed-principal"})];
        tryCompare(dialog, "opened", false);
        control(window, "onlineAccountsSharingConfirm").clicked();
        compare(sharingSpy.count, 0);
    }
    function test_pauseIsReceiptQualifiedAndKeepsCache() {
        const window = make(); window.page.calendarSharingAvailable = true;
        window.page.accounts = [Object.assign(caldavAccount(), {calendarSharing: {enabled: true, status: "active", errorCode: ""}})];
        verify(control(window, "onlineAccountsSharingStatus").text.indexOf("upload is not confirmed") >= 0);
        clickPage(window, "onlineAccountsSharingPause");
        const dialog = control(window, "onlineAccountsSharingDialog"); tryCompare(dialog, "opened", true);
        const disclosure = control(window, "onlineAccountsSharingDisclosure").text;
        verify(disclosure.indexOf("pause is unconfirmed") >= 0);
        verify(disclosure.indexOf("not erasure or a read-only archive") >= 0);
        mouseClick(control(window, "onlineAccountsSharingConfirm"));
        compare(Array.from(sharingSpy.signalArguments[0]), ["calendar", false]);
        window.page.accounts = [Object.assign(caldavAccount(), {calendarSharing: {enabled: false, status: "pause-unconfirmed", errorCode: "timeout"}})];
        compare(control(window, "onlineAccountsSharingPause").text, "Retry pause");
        verify(!control(window, "onlineAccountsSharingEnable").visible);
        verify(control(window, "onlineAccountsSharingStatus").text.indexOf("Pause not confirmed") === 0);
        window.page.operation = "pause-calendar-sharing"; window.page.busy = true;
        verify(!control(window, "onlineAccountsCancelOperation").visible);
    }
    function test_sharingDialogCompactReachability_data() {
        return [{tag: "ltr", rtl: false}, {tag: "rtl", rtl: true}];
    }
    function test_sharingDialogCompactReachability(data) {
        const window = make(); window.page.accounts = [caldavAccount()]; window.page.calendarSharingAvailable = true;
        window.page.LayoutMirroring.enabled = data.rtl; window.page.LayoutMirroring.childrenInherit = true;
        window.page.openSharing(true); tryCompare(control(window, "onlineAccountsSharingDialog"), "opened", true);
        control(window, "onlineAccountsSharingDialog").height = 280;
        for (const name of ["onlineAccountsSharingCancel", "onlineAccountsSharingConfirm"]) {
            const item = control(window, name); verify(item.height >= 44);
            const p = item.mapToItem(window.contentItem, 0, 0);
            verify(p.x >= 0 && p.x + item.width <= window.width);
            verify(p.y >= 0 && p.y + item.height <= window.height);
        }
        const dialog = control(window, "onlineAccountsSharingDialog");
        verify(dialog.contentItem.contentWidth <= dialog.contentItem.availableWidth);
        verify(dialog.contentItem.contentItem.contentHeight > dialog.contentItem.availableHeight,
            "A height-constrained disclosure must scroll without moving its footer out of view.");
    }
}
