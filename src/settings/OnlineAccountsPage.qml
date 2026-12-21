pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root
    objectName: "onlineAccountsPage"
    font.family: ShellTheme.fontFamily
    property bool serviceAvailable: false
    property var contactAccounts: null
    property var driveAccess: ({})
    property bool savingDriveAccess: false
    property string driveAccessError: ""
    property bool filesEnabled: false
    readonly property var selectedDrive: selectedAccount?.files && driveAccess[selectedAccountId]
    signal driveVisibilityRequested(string accountId, string revision, bool enabled)
    property var notesAccess: ({})
    property string notesAccessError: ""
    property bool savingNotesAccess: false
    property bool notepaddEnabled: false
    readonly property bool fastmailNotes: selectedAccount?.provider === "fastmail"
        && !!selectedAccount.email?.lastChecked && selectedAccount.email.incoming?.protocol === "imap"
        && selectedAccount.email.incoming.host === "imap.fastmail.com"
        && selectedAccount.email.incoming.port === 993 && selectedAccount.email.incoming.security === "implicit-tls"
        && selectedAccount.email.incoming.authentication === "password"
    readonly property bool notesIdentity: !!selectedAccount?.lastChecked && !selectedAccount.removalPending
        && (fastmailNotes || (selectedAccount.provider === "nextcloud" && !selectedAccount.calendarOnly))
    readonly property bool notesReconnect: fastmailNotes
        ? selectedEmailService?.authorization !== "authorized" : selectedAccount?.status === "reconnect-required"
    readonly property bool canChangeNotes: notesIdentity && selectedUsable && !savingNotesAccess
        && !!notesAccess.revision && (notesAccess.enabled
            || (notepaddEnabled && !notesReconnect))
    readonly property string notesRetention: fastmailNotes
        ? qsTr("Downloaded notes and drafts stay on this computer. In Notepadd, choose Keep Locally or Remove Copies. Your originals stay on Fastmail.")
        : qsTr("Sync stops. Downloaded notes and offline changes stay on this computer in a disconnected collection. In Notepadd, choose Keep Locally to move them to On This Computer or Remove Copies to delete them from this computer.")
    signal notesAccessRequested(string accountId, string revision, bool enabled)
    readonly property var contactAccount: contactsDialog.accounts.find(row => row.id === selectedAccountId)
    readonly property bool canLinkContacts: !!contactAccounts && !!selectedAccount
        && contactsDialog.providerIndex(selectedAccount.provider) >= 0

    AccountContactsDialog {
        id: contactsDialog
        client: root.contactAccounts
        available: !!client && root.serviceAvailable && root.storeReady && root.visible
        controlsEnabled: root.controlsEnabled
    }
    property bool storeReady: false
    property bool googleAvailable: false
    property bool microsoftAvailable: false
    property bool fastmailAvailable: false
    property bool dropboxAvailable: false
    property bool protonMailAvailable: false
    property bool protonDriveAvailable: false
    property bool icloudDriveAvailable: false
    property string icloudDriveChallenge: ""
    property string icloudDriveChallengeHint: ""
    property bool caldavAvailable: false
    property bool calendarSharingAvailable: false
    property int serviceModelVersion: 0
    readonly property bool standardsAvailable: serviceModelVersion >= 2
    readonly property bool registeredServicesAvailable: serviceModelVersion >= 3
    readonly property bool companionServicesAvailable: serviceModelVersion >= 4
    readonly property bool experimentalServicesAvailable: serviceModelVersion >= 5
    readonly property bool emailConsumerAvailable: serviceModelVersion >= 6
    property bool emaildComponentAvailable: false
    property bool emaildComponentEnabled: false
    readonly property bool emaildActivationAllowed: emaildComponentAvailable
        && emaildComponentEnabled
    property bool busy: false
    property var accounts: []
    property string errorText: ""
    property string notice: ""
    property string operation: ""
    property bool cancelling: false
    property real contentTopMargin: SettingsMetrics.pageTop
    property string selectedAccountId: ""
    readonly property var selectedAccount: accountForId(selectedAccountId)
    readonly property var selectedCalendarService: serviceFor(selectedAccount, "calendar")
    readonly property var selectedEmailService: serviceFor(selectedAccount, "email")
    readonly property var selectedFilesService: serviceFor(selectedAccount, "files")
    readonly property string driveIssue: {
        const service = selectedFilesService;
        if (!selectedAccount || selectedAccount.provider !== "microsoft" || !service) return "";
        if (service.validation === "failed") {
            if (service.connectionErrorCode === "discovery-unavailable") return "drive-unavailable";
            if (service.connectionErrorCode === "identity-mismatch") return "drive-changed";
        }
        // Older connections could retain consent without discovering a drive.
        if (providerApi(selectedAccount.files) && !selectedAccount.files.resourceId)
            return "drive-unavailable";
        return "";
    }
    readonly property bool controlsEnabled: serviceAvailable && storeReady && !busy
    readonly property bool selectedUsable: selectedAccount !== null && !selectedAccount.removalPending
        && !selectedAccount.busy && controlsEnabled
    signal addRequested(string server, string reconnectAccountId)
    signal googleAddRequested(string reconnectAccountId)
    signal microsoftAddRequested(string reconnectAccountId)
    signal fastmailAddRequested(string reconnectAccountId)
    signal dropboxAddRequested(string reconnectAccountId)
    signal protonMailConnectRequested(string reconnectAccountId, string mailboxIdentity,
        string bridgePassword, int imapPort, string imapSecurity,
        int smtpPort, string smtpSecurity, string certificateSha256)
    signal protonDriveConnectRequested(string reconnectAccountId)
    signal icloudDriveConnectRequested(string accountId, string appleAccount,
        string primaryPassword, bool retainPrimaryPassword)
    signal icloudDriveChallengeSubmitted(string response)
    signal icloudDrivePromptResetRequested()
    signal serviceAuthorizationRequested(string accountId, string serviceKind)
    signal caldavAddRequested(string provider, string server, string loginName, string appPassword, string reconnectAccountId)
    signal calendarsConnectRequested(string accountId, string loginName, string appPassword)
    signal calendarsCheckRequested(string accountId)
    signal calendarsDisconnectRequested(string accountId)
    signal calendarSharingRequested(string accountId, bool enabled)
    signal mailConnectRequested(string accountId, string provider,
        string incomingHost, int incomingPort, string incomingSecurity,
        string incomingLogin, string incomingPassword,
        string outgoingHost, int outgoingPort, string outgoingSecurity,
        string outgoingLogin, string outgoingPassword)
    signal emailCheckRequested(string accountId)
    signal emailDisconnectRequested(string accountId)
    signal emailConsumerStateRequested(string accountId, string activationState,
                                       bool backgroundEnabled)
    signal filesConnectRequested(string accountId, string provider, string server,
                                 string loginName, string appPassword)
    signal filesCheckRequested(string accountId)
    signal filesDisconnectRequested(string accountId)
    signal checkRequested(string accountId)
    signal removeRequested(string accountId)
    signal cancelRequested()
    signal refreshRequested()
    background: Rectangle { color: ShellTheme.canvas }

    function accountForId(id) {
        for (let index = 0; index < accounts.length; ++index)
            if (accounts[index].id === id) return accounts[index];
        return null;
    }
    function serviceFor(account, name) {
        if (!account || !account.services || typeof account.services !== "object") return null;
        return account.services[name] || null;
    }
    function serviceImplemented(service) {
        return standardsAvailable && service && service.implementation !== "not-implemented"
            && service.providerCapability !== "not-offered";
    }
    function providerApi(connection) {
        return connection && connection.connectionMethod === "provider-api";
    }
    function officialCompanion(connection) {
        return connection && connection.connectionMethod === "official-companion";
    }
    function experimentalAdapter(connection) {
        return connection && connection.connectionMethod === "experimental-adapter";
    }
    function browserService(account, kind) {
        if (!registeredServicesAvailable || !account) return false;
        if (account.provider === "google" || account.provider === "microsoft") return true;
        if (account.provider === "fastmail" && kind === "email")
            return account.email ? providerApi(account.email) : account.server === "https://api.fastmail.com";
        return account.provider === "dropbox" && kind === "files";
    }
    function providerKinds(provider, existingAccount) {
        switch (provider) {
        case "nextcloud": return existingAccount && standardsAvailable ? ["email", "files"] : ["account"];
        case "google": case "microsoft": return ["account"];
        case "fastmail": {
            const kinds = [];
            if (fastmailAvailable) kinds.push("account");
            if (caldavAvailable) kinds.push("calendar");
            if (standardsAvailable) kinds.push("email", "files");
            if (kinds.length === 0) kinds.push("account");
            return kinds;
        }
        case "dropbox": return registeredServicesAvailable ? ["files"] : [];
        case "proton": return companionServicesAvailable ? ["email", "files"] : [];
        case "icloud": {
            const kinds = [];
            if (caldavAvailable) kinds.push("calendar");
            if (standardsAvailable) kinds.push("email");
            if (existingAccount && experimentalServicesAvailable) kinds.push("files");
            if (kinds.length === 0) kinds.push("calendar");
            return kinds;
        }
        case "yahoo": {
            const kinds = [];
            if (caldavAvailable) kinds.push("calendar");
            if (standardsAvailable) kinds.push("email");
            if (kinds.length === 0) kinds.push("calendar");
            return kinds;
        }
        case "mailbox": case "synology": return standardsAvailable ? ["email", "files"] : [];
        case "custom": {
            const kinds = [];
            if (caldavAvailable) kinds.push("calendar");
            if (standardsAvailable) kinds.push("email", "files");
            if (kinds.length === 0) kinds.push("calendar");
            return kinds;
        }
        case "caldav": return ["calendar"];
        default: return [];
        }
    }
    function kindName(kind) {
        switch (kind) {
        case "account": return qsTr("Account");
        case "calendar": return qsTr("Calendar");
        case "email": return qsTr("Email");
        case "files": return qsTr("Files");
        default: return "";
        }
    }
    function accountLogin(account) {
        if (!account) return "";
        if (account.email && account.email.incoming) return account.email.incoming.loginName || "";
        if (account.files) return account.files.loginName || "";
        return account.displayName || "";
    }
    function iCloudAppleAccountHint(account) {
        if (!account) return "";
        const candidates = [account.email && account.email.incoming
            ? account.email.incoming.loginName : "", account.displayName || "", account.identity || ""];
        for (let index = 0; index < candidates.length; ++index) {
            const candidate = String(candidates[index] || "").trim();
            const at = candidate.indexOf("@");
            if (candidate.length > 0 && candidate.length <= 254 && at > 0
                    && at === candidate.lastIndexOf("@") && at < candidate.length - 1
                    && !/[:\[\]=\r\n]/.test(candidate)) return candidate;
        }
        return "";
    }
    function authorizedOperationsText(connection) {
        if (!providerApi(connection) || !connection.authorizedOperations) return "";
        const labels = [];
        for (let index = 0; index < connection.authorizedOperations.length; ++index) {
            const operation = connection.authorizedOperations[index];
            labels.push(operation === "read" ? qsTr("Read") : operation === "write" ? qsTr("Write")
                : operation === "send" ? qsTr("Send") : operation);
        }
        return labels.join(qsTr(", "));
    }
    function calendarCollections(account) {
        return account && account.calendar && !providerApi(account.calendar) && account.calendar.calendars
            ? account.calendar.calendars : [];
    }
    function mailEndpointText(endpoint) {
        if (!endpoint) return "";
        const security = endpoint.security === "starttls-required" ? qsTr("required STARTTLS") : qsTr("implicit TLS");
        return qsTr("%1:%2 · %3").arg(endpoint.host).arg(endpoint.port).arg(security);
    }
    function filesQuotaText(connection) {
        if (!connection) return "";
        const used = connection.quotaUsedBytes || "";
        const available = connection.quotaAvailableBytes || "";
        if (used.length > 0 && available.length > 0)
            return qsTr("Provider quota metadata: %1 bytes used · %2 bytes available").arg(used).arg(available);
        if (used.length > 0) return qsTr("Provider quota metadata: %1 bytes used").arg(used);
        if (available.length > 0) return qsTr("Provider quota metadata: %1 bytes available").arg(available);
        return "";
    }
    function openEmail(account) {
        if (!standardsAvailable) return;
        const target = account || null;
        const provider = target ? target.provider : providerPicker.currentProvider;
        if (provider === "proton") {
            protonDialog.openFor("email", target && officialCompanion(target.email) ? target.id : "");
            return;
        }
        mailDialog.openFor(target ? target.id : "", target ? target.provider : providerPicker.currentProvider,
            providerName(target ? target.provider : providerPicker.currentProvider),
            target ? target.email : null, accountLogin(target));
    }
    function openFiles(account) {
        const target = account || null;
        const provider = target ? target.provider : providerPicker.currentProvider;
        if (provider === "icloud") {
            if (!experimentalServicesAvailable || !target || target.removalPending) return;
            icloudDriveDialog.accountId = target.id;
            icloudDriveDialog.openFor(iCloudAppleAccountHint(target),
                experimentalAdapter(target.files)
                    && target.files.retentionMode === "primary-password-retained");
            return;
        }
        if (!standardsAvailable) return;
        if (provider === "proton") {
            protonDialog.openFor("files", target && officialCompanion(target.files) ? target.id : "");
            return;
        }
        filesDialog.openFor(target ? target.id : "", target ? target.provider : providerPicker.currentProvider,
            providerName(target ? target.provider : providerPicker.currentProvider),
            target ? target.server : "", target ? target.files : null, accountLogin(target));
    }
    function openServiceAuthorization(kind) {
        if (!selectedUsable || !browserService(selectedAccount, kind)) return;
        serviceAuthorizationDialog.accountId = selectedAccountId;
        serviceAuthorizationDialog.kind = kind;
        serviceAuthorizationDialog.open();
    }
    function requestServiceDisconnect(kind) {
        if (!selectedUsable || ["calendar", "email", "files"].indexOf(kind) < 0) return;
        disconnectDialog.accountId = selectedAccountId;
        disconnectDialog.kind = kind;
        disconnectDialog.open();
    }
    function serviceStatusText(service, name) {
        if (!service) return qsTr("Status unavailable");
        if (service.providerCapability === "not-offered") return qsTr("Not provided by this account");
        if (service.implementation === "not-implemented") return qsTr("Unavailable in this build");
        if (service.readiness === "registration-unavailable") return qsTr("Provider setup unavailable");
        if (service.readiness === "dependency-unavailable") return qsTr("Required service unavailable");
        if (service.readiness === "policy-blocked") return qsTr("Blocked by provider policy");
        if (service.authorization === "removal-pending") return qsTr("Removal pending");
        if (service.authorization === "reconnect-required") return qsTr("Reconnect required");
        if (service.validation === "offline") return qsTr("Server unavailable · connection retained");
        if (service.validation === "blocked") return qsTr("Connection blocked");
        if (name === "files" && driveIssue === "drive-changed") return qsTr("Drive changed");
        if (name === "files" && driveIssue === "drive-unavailable") return qsTr("No drive available");
        if (service.authorization === "not-authorized") return qsTr("Not connected");
        if (service.validation === "failed") return qsTr("Connection needs attention");
        if (service.consumerState === "starting") return name === "email"
            ? qsTr("Enabled for Emaild") : qsTr("Enabling sharing…");
        if (service.consumerState === "pausing") return name === "email"
            ? qsTr("Pausing Emaild…") : qsTr("Pausing sharing…");
        if (service.consumerState === "pause-unconfirmed") return name === "email"
            ? qsTr("Emaild pause not confirmed") : qsTr("Sharing pause not confirmed");
        if (service.consumerState === "backend-unavailable") return qsTr("Connected · sharing unavailable");
        if (service.consumerState === "vault-locked") return qsTr("Connected · keyring locked");
        if (service.consumerState === "reconnect-required") return qsTr("Reconnect required");
        if (service.consumerState === "offline") return qsTr("Connected · sharing offline");
        if (service.consumerState === "binding-changed") return qsTr("Connected · check required");
        if (service.consumerState === "error") return qsTr("Connected · sharing needs attention");
        if (service.consumerState === "active" && service.syncHealth === "degraded") return qsTr("Available · sync degraded");
        if (service.consumerState === "active" && service.syncHealth === "offline") return qsTr("Available · sync offline");
        if (service.consumerState === "active" && service.syncHealth === "blocked") return qsTr("Available · sync blocked");
        if (service.consumerState === "active") return qsTr("Available to applications");
        if (service.consumerState === "paused") return name === "email"
            ? qsTr("Connected · Emaild paused") : qsTr("Connected · sharing paused");
        if (name === "calendar" && service.consumerState === "unavailable"
                && service.authorization === "authorized") return qsTr("Connected · sharing unavailable");
        if (service.authorization === "authorized" && service.validation === "valid")
            return name === "calendar" && !providerApi(selectedAccount ? selectedAccount.calendar : null)
                ? qsTr("Connected · sharing off") : qsTr("Connected");
        if (service.authorization === "authorized" && service.validation === "not-checked")
            return qsTr("Saved · not checked this session");
        return qsTr("Status unavailable");
    }
    function serviceStatusTone(service) {
        if (!service) return "neutral";
        if (service.validation === "failed" || service.readiness === "policy-blocked") return "error";
        if (service.authorization === "reconnect-required" || service.authorization === "removal-pending"
                || service.validation === "offline" || service.validation === "blocked"
                || service.readiness === "registration-unavailable" || service.readiness === "dependency-unavailable"
                || service.consumerState === "pause-unconfirmed" || service.syncHealth === "degraded"
                || service.syncHealth === "offline" || service.syncHealth === "blocked") return "warning";
        if (service.consumerState === "active" || (service.authorization === "authorized" && service.validation === "valid"))
            return "positive";
        if (service.implementation === "not-implemented" || service.providerCapability === "not-offered"
                || service.authorization === "not-authorized" || service.validation === "not-checked") return "info";
        return "neutral";
    }
    function calendarServiceSummary(account, service) {
        if (!service) return qsTr("Calendar service details are unavailable for this saved account.");
        if (service.providerCapability === "not-offered") return qsTr("This account does not offer a Calendar service through this connection.");
        if (service.implementation === "not-implemented") {
            if (account && (account.provider === "google" || account.provider === "microsoft"))
                return qsTr("This sign-in currently verifies account identity only. Calendar permission was not requested for this provider.");
            return qsTr("Calendar access is not implemented for this account in this build.");
        }
        if (service.readiness === "registration-unavailable") return qsTr("Calendar access needs provider registration that is not configured in this build.");
        if (service.readiness === "dependency-unavailable") return qsTr("The required local calendar service is unavailable. Existing connection details remain retained.");
        if (service.readiness === "policy-blocked") return qsTr("The provider or organization policy does not currently allow Calendar access.");
        if (service.authorization === "not-authorized") {
            if (account && (account.provider === "google" || account.provider === "microsoft"))
                return qsTr("Authorize Calendar separately in your provider. This does not change Email or Files access.");
            if (account && account.provider === "nextcloud") return qsTr("Connect calendars using the retained Nextcloud account authorization.");
            if (account && account.provider === "fastmail") return qsTr("Connect calendars separately with a Fastmail app password.");
            return qsTr("Calendar access has not been connected for this account.");
        }
        if (account && providerApi(account.calendar))
            return qsTr("Provider Calendar access is securely saved. No events were downloaded, and this connection is not currently available to Calendard or another event-sync application.");
        return qsTr("Connection validation and event sharing are separate. Sharing remains under your control.");
    }
    function emailServiceSummary(account, service) {
        if (!service) return qsTr("Email service details are unavailable for this saved account.");
        if (serviceImplemented(service)) {
            if (emailConsumerAvailable && service.authorization === "authorized") {
                if (!emaildComponentAvailable)
                    return qsTr("Emaild component status is unavailable. This account's saved Email permission is unchanged.");
                if (!emaildComponentEnabled)
                    return qsTr("Emaild is turned off under Components. This account's saved Email permission and retained local work are unchanged.");
                if (service.activationState === "active") {
                    return service.backgroundEnabled
                        ? qsTr("Choose Sync inbox in Emaild to discover folders. Use Sync all in a combined mailbox to refresh every enabled account. A refresh can finish after the window closes.")
                        : qsTr("Choose Sync inbox in Emaild to discover folders. Use Sync all in a combined mailbox to refresh every enabled account. Closing Emaild cancels this account’s refresh.");
                }
                if (service.activationState === "paused")
                    return qsTr("Emaild access is paused. The Online Account authorization remains saved; any retained local mail state stays on this computer, and this Settings view did not read mailbox metadata.");
                if (service.activationState === "pausing")
                    return qsTr("Emaild is safely pausing this account. New access is already blocked while local drafts, queued work and any other retained state are checked.");
                if (service.activationState === "pause-unconfirmed")
                    return qsTr("New Emaild credential leases are blocked, but Emaild did not confirm a safe pause barrier. Drafts, outbox entries and any retained local mail state remain stored. Retry pause or removal before disconnecting Email access.");
                if (service.activationState === "off-retained")
                    return qsTr("Emaild access is off. Protected local drafts, queued work or other retained local state remain, so the provider Email authorization cannot be disconnected yet. Retry safe removal after reviewing the retained work, or resume the account.");
            }
            if (account && account.provider === "proton") return !officialCompanion(account.email)
                ? qsTr("Sign in to Proton Mail Bridge, then link your mailbox as a separate account. Your Drive connection stays unchanged.")
                : qsTr("Bridge's local encrypted IMAP and SMTP endpoints were authenticated without reading messages or sending mail. Bridge remains the cloud-session owner.");
            if (account && providerApi(account.email))
                return qsTr("Provider Email access was verified without reading messages or sending mail. No mail application or background sync was enabled.");
            return service.authorization === "not-authorized"
                ? browserService(account, "email")
                    ? qsTr("Authorize Email independently in your provider. Calendar and Files access remain unchanged.")
                    : qsTr("Connect encrypted IMAP and SMTP independently from Calendar and Files.")
                : emailConsumerAvailable
                    ? qsTr("The saved Email connection is ready for Emaild and off by default. No mailbox metadata or messages were downloaded, and no background activity was started.")
                    : qsTr("The saved endpoints were authenticated without reading messages or sending mail. No mail application or background mail service was enabled.");
        }
        if (!account) return qsTr("Email access is unavailable in this build.");
        switch (account.provider) {
        case "google": return qsTr("This sign-in requested identity access only; Gmail permission was not requested.");
        case "microsoft": return qsTr("This sign-in requested identity access only; Microsoft Mail permission was not requested.");
        case "fastmail": return account.calendarOnly
            ? qsTr("The retained app password is used only for this Calendar connection and is not reused for email.")
            : qsTr("This account grants only Fastmail's core session permission; mail permission was not requested.");
        case "icloud": case "yahoo": return qsTr("The retained app password is used only for this Calendar connection and is not reused for email.");
        case "nextcloud": return qsTr("This connection does not establish a mailbox. Email requires separate mail-server access.");
        case "caldav": return qsTr("A CalDAV connection does not grant email access.");
        default: return qsTr("Email access is unavailable in this build.");
        }
    }
    function filesServiceSummary(account, service) {
        if (!service) return qsTr("Files service details are unavailable for this saved account.");
        if (account && account.provider === "icloud" && experimentalServicesAvailable) {
            if (service.readiness === "dependency-unavailable")
                return qsTr("Experimental iCloud Drive needs exactly rclone 1.75.1 at /usr/bin/rclone. Calendar and Email remain connected and independent.");
            if (service.authorization === "not-authorized")
                return qsTr("Connect experimental iCloud Drive separately with your primary Apple Account password and two-factor approval. Only the bounded Drive service/session is validated.");
            return qsTr("The experimental adapter validated the Drive service/session only. It did not fetch root metadata or list, download, upload, rename, delete, mount, synchronize or index files.");
        }
        if (serviceImplemented(service)) {
            if (account && account.provider === "proton") return !officialCompanion(account.files)
                ? qsTr("Sign in to the Proton Drive CLI, then link it as a separate account. Your Bridge connection stays unchanged.")
                : qsTr("The official CLI session passed a bounded root check. No files were listed, transferred, mounted, synchronized or indexed.");
            if (driveIssue === "drive-unavailable")
                return qsTr("Microsoft returned no OneDrive for this account. Try again when a drive is available.");
            if (driveIssue === "drive-changed")
                return qsTr("Microsoft returned a different drive. Disconnect Files and reconnect to use it. Disconnecting leaves remote files untouched.");
            if (selectedDrive) {
                if (!filesEnabled) return qsTr("Enable Files under Components to browse this drive. You can still turn off access here.");
                return selectedDrive.visible
                    ? qsTr("Open this drive in Files to browse it. Hiding it stops access and leaves your files in place.")
                    : qsTr("Allow Files to browse and change this drive. Showing it does not start synchronization or indexing.");
            }
            if (account && providerApi(account.files))
                return qsTr("Provider Files access was verified with a bounded metadata check. No files were listed, downloaded, mounted, synchronized or indexed.");
            return service.authorization === "not-authorized"
                ? browserService(account, "files")
                    ? qsTr("Authorize Files independently in your provider. Calendar and Email access remain unchanged.")
                    : qsTr("Connect one HTTPS WebDAV collection independently from Calendar and Email.")
                : qsTr("The saved WebDAV root was checked without listing or transferring files. No mount, sync job or Searchd indexing was enabled.");
        }
        if (!account) return qsTr("Files access is unavailable in this build.");
        switch (account.provider) {
        case "google": return qsTr("This sign-in requested identity access only; Google Drive permission was not requested.");
        case "microsoft": return qsTr("This sign-in requested identity access only; OneDrive permission was not requested.");
        case "nextcloud": return qsTr("Nextcloud can provide WebDAV files, but this build has no Files connection for this account.");
        case "fastmail": return qsTr("No Files or WebDAV access is connected for this account.");
        case "icloud": return qsTr("The Calendar app password does not authorize iCloud Drive access.");
        case "yahoo": return qsTr("Yahoo does not provide a supported Files service through this account.");
        case "caldav": return qsTr("A CalDAV connection does not grant file access.");
        default: return qsTr("Files access is unavailable in this build.");
        }
    }
    function connectionMethodText(account) {
        if (!account) return "";
        if (account.provider === "proton") {
            if (officialCompanion(account.email)) return qsTr("Official Proton Mail Bridge companion");
            if (officialCompanion(account.files)) return qsTr("Official Proton Drive CLI companion");
            return qsTr("Official Proton companion");
        }
        if (account.provider === "dropbox") return qsTr("Dropbox Files provider authorization");
        if (account.calendarOnly) return qsTr("Calendar app password over HTTPS");
        if (!account.server && account.email && account.files) return qsTr("Email and WebDAV app passwords");
        if (!account.server && account.email) return qsTr("IMAP and SMTP app password");
        if (!account.server && account.files) return qsTr("WebDAV app password over HTTPS");
        if (account.provider === "fastmail") return qsTr("Browser authorization");
        return qsTr("Provider browser sign-in");
    }
    function statusText(status) {
        switch (status) {
        case "connected": return qsTr("Verified this session");
        case "saved": return qsTr("Saved · not checked this session");
        case "offline": return qsTr("Server unavailable · account retained");
        case "reconnect-required": return qsTr("Reconnect required");
        case "vault-locked": return qsTr("Keyring locked");
        case "removal-pending": return qsTr("Removal pending");
        case "cleanup-required": return qsTr("Credential cleanup required");
        case "storage-error": return qsTr("Account storage needs attention");
        default: return qsTr("Connection status unavailable");
        }
    }
    function providerName(provider) {
        switch (provider) {
        case "google": return qsTr("Google");
        case "microsoft": return qsTr("Microsoft");
        case "nextcloud": return qsTr("Nextcloud");
        case "fastmail": return qsTr("Fastmail");
        case "dropbox": return qsTr("Dropbox");
        case "proton": return qsTr("Proton");
        case "icloud": return qsTr("iCloud");
        case "yahoo": return qsTr("Yahoo");
        case "mailbox": return qsTr("mailbox.org");
        case "synology": return qsTr("Synology NAS");
        case "custom": return qsTr("Custom server");
        case "webdav": return qsTr("WebDAV");
        case "caldav": return qsTr("CalDAV");
        default: return qsTr("Unknown provider");
        }
    }
    function openAdd(reconnectId) {
        if (!controlsEnabled) return;
        const account = accountForId(reconnectId);
        if (reconnectId.length > 0 && (!account || account.removalPending)) return;
        addDialog.reconnectId = reconnectId;
        addDialog.calendarAccountId = "";
        providerPicker.currentIndex = account ? Math.max(0, providerPicker.providers.indexOf(account.provider)) : 0;
        addDialog.selectedKind = !account ? addDialog.defaultKind() : account.calendarOnly ? "calendar"
            : account.provider === "dropbox" ? "files" : "account";
        addDialog.reviewing = reconnectId.length > 0;
        serverField.text = account ? account.server : "";
        addDialog.clearCredentials();
        addDialog.open();
    }
    function openCalendars() {
        if (!selectedUsable || !caldavAvailable || !selectedAccount) return;
        if (selectedAccount.provider === "nextcloud") {
            calendarsConnectRequested(selectedAccountId, "", "");
        } else if (selectedAccount.provider === "fastmail") {
            openAdd("");
            addDialog.calendarAccountId = selectedAccountId;
            providerPicker.currentIndex = 3;
            addDialog.selectedKind = "calendar";
            addDialog.reviewing = true;
            addDialog.focusReview();
        }
    }
    function calendarStatusText(status) {
        switch (status) {
        case "connected": return qsTr("Calendar connection checked this session");
        case "saved": return qsTr("Calendar connection saved · not checked this session");
        case "offline": return qsTr("Calendar server unavailable · connection retained");
        case "reconnect-required": return qsTr("Calendar connection needs a new app password");
        case "storage-error": return qsTr("Calendar connection storage needs attention");
        case "vault-locked": return qsTr("Keyring locked · unlock to check calendars");
        default: return qsTr("Calendars are not connected");
        }
    }
    function sharingStatusText(status) {
        switch (status) {
        case "active": return qsTr("Sharing enabled · provider upload is not confirmed here");
        case "starting": return qsTr("Enabling calendar sharing…");
        case "pausing": return qsTr("Pausing calendar sharing…");
        case "paused": return qsTr("Sharing paused · downloaded events and offline changes retained");
        case "pause-unconfirmed": return qsTr("Pause not confirmed. The calendar service has not acknowledged that synchronization stopped. Retry pause.");
        case "backend-unavailable": return qsTr("The required calendar backend is unavailable. Sharing cannot start until a compatible backend is installed and running.");
        case "vault-locked": return qsTr("Unlock your system keyring to resume calendar sharing.");
        case "reconnect-required": return qsTr("Reconnect calendars to renew access. Downloaded events are retained.");
        case "offline": return qsTr("Calendar service or server unavailable. Downloaded events are retained.");
        case "binding-changed": return qsTr("The calendar connection changed. Check or reconnect this account before sharing again.");
        case "unavailable": return qsTr("Calendar sharing is unavailable because its local state could not be secured. Your account remains visible, but sharing stays off until storage is repaired.");
        default: return qsTr("Calendar sharing is off. Only calendar names have been discovered.");
        }
    }
    function sharingAllowed(id) {
        const account = accountForId(id);
        return controlsEnabled && calendarSharingAvailable && account !== null
            && !!account.calendar && !providerApi(account.calendar)
            && !account.busy && !account.removalPending;
    }
    function sharingIdentity(id) {
        const account = accountForId(id);
        return account ? JSON.stringify([account.provider, account.identity, account.calendar, account.calendarSharing]) : "";
    }
    function openSharing(enabled) {
        if (!sharingAllowed(selectedAccountId)) return;
        sharingDialog.accountId = selectedAccountId;
        sharingDialog.enableSharing = enabled;
        sharingDialog.accountSnapshot = sharingIdentity(selectedAccountId);
        sharingDialog.open();
    }
    onAccountsChanged: {
        if (!accountForId(selectedAccountId)) selectedAccountId = accounts.length > 0 ? accounts[0].id : "";
        if (removeDialog.opened && !accountForId(removeDialog.accountId)) removeDialog.close();
        if (sharingDialog.opened && (!sharingAllowed(sharingDialog.accountId)
                || sharingIdentity(sharingDialog.accountId) !== sharingDialog.accountSnapshot)) sharingDialog.close();
        if (addDialog.opened && addDialog.reconnectId.length > 0
                && (!accountForId(addDialog.reconnectId) || accountForId(addDialog.reconnectId).removalPending)) addDialog.close();
        if (addDialog.opened && addDialog.calendarAccountId.length > 0
                && (!accountForId(addDialog.calendarAccountId) || accountForId(addDialog.calendarAccountId).removalPending)) addDialog.close();
        if (mailDialog.opened && mailDialog.accountId.length > 0
                && (!accountForId(mailDialog.accountId) || accountForId(mailDialog.accountId).removalPending)) mailDialog.close();
        if (filesDialog.opened && filesDialog.accountId.length > 0
                && (!accountForId(filesDialog.accountId) || accountForId(filesDialog.accountId).removalPending)) filesDialog.close();
        if (protonDialog.opened && protonDialog.reconnectAccountId.length > 0
                && (!accountForId(protonDialog.reconnectAccountId)
                    || accountForId(protonDialog.reconnectAccountId).removalPending)) protonDialog.close();
        if (icloudDriveDialog.opened && (!accountForId(icloudDriveDialog.accountId)
                || accountForId(icloudDriveDialog.accountId).provider !== "icloud"
                || accountForId(icloudDriveDialog.accountId).removalPending)) icloudDriveDialog.close();
        if (disconnectDialog.opened && (!accountForId(disconnectDialog.accountId)
                || accountForId(disconnectDialog.accountId).removalPending)) disconnectDialog.close();
        if (serviceAuthorizationDialog.opened && (!accountForId(serviceAuthorizationDialog.accountId)
                || accountForId(serviceAuthorizationDialog.accountId).removalPending)) serviceAuthorizationDialog.close();
    }
    onControlsEnabledChanged: {
        if (!controlsEnabled) {
            addDialog.close(); removeDialog.close(); sharingDialog.close();
            mailDialog.close(); filesDialog.close(); protonDialog.close(); disconnectDialog.close();
            serviceAuthorizationDialog.close();
            if (!serviceAvailable || !storeReady) icloudDriveDialog.close();
        }
    }
    onStandardsAvailableChanged: if (!standardsAvailable) {
        mailDialog.close(); filesDialog.close(); protonDialog.close(); disconnectDialog.close();
    }
    onCompanionServicesAvailableChanged: if (!companionServicesAvailable) protonDialog.close()
    onExperimentalServicesAvailableChanged: if (!experimentalServicesAvailable) icloudDriveDialog.close()
    onProtonMailAvailableChanged: if (!protonMailAvailable && protonDialog.opened
            && protonDialog.emailMode) protonDialog.close()
    onProtonDriveAvailableChanged: if (!protonDriveAvailable && protonDialog.opened
            && !protonDialog.emailMode) protonDialog.close()
    onCalendarSharingAvailableChanged: if (!calendarSharingAvailable) sharingDialog.close()
    onVisibleChanged: if (!visible) {
        addDialog.close(); removeDialog.close(); sharingDialog.close();
        mailDialog.close(); filesDialog.close(); protonDialog.close();
        if (icloudDriveDialog.opened) {
            const activeICloudDriveOperation = root.busy
                && (root.operation === "connect-icloud-files"
                    || root.operation === "reconnect-icloud-files");
            if (activeICloudDriveOperation) icloudDriveDialog.reject();
            else icloudDriveDialog.close();
        }
        disconnectDialog.close(); serviceAuthorizationDialog.close();
    }
    onBusyChanged: if (!busy && icloudDriveDialog.opened) Qt.callLater(() => {
        if (icloudDriveDialog.opened && !root.busy && root.icloudDriveChallenge.length === 0)
            icloudDriveDialog.close();
    })
    function revealStatus() {
        Qt.callLater(() => {
            if (root.visible && (root.errorText.length > 0 || root.notice.length > 0 || root.operation.length > 0))
                scroll.contentItem.contentY = 0;
        });
    }
    function revealFocused(item) {
        Qt.callLater(() => {
            if (!root.visible || !item.activeFocus) return;
            const flick = scroll.contentItem;
            const y = item.mapToItem(flick.contentItem, 0, 0).y;
            const top = flick.contentY;
            if (y < top) flick.contentY = Math.max(0, y - 12);
            else if (y + item.height > top + flick.height)
                flick.contentY = Math.min(flick.contentHeight - flick.height, y + item.height - flick.height + 12);
        });
    }
    onErrorTextChanged: if (errorText.length > 0) revealStatus()
    onNoticeChanged: if (notice.length > 0) revealStatus()
    onOperationChanged: if (operation.length > 0) revealStatus()

    SettingsScrollView {
        id: scroll
        objectName: "onlineAccountsScroll"
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            width: scroll.availableWidth
            spacing: SettingsMetrics.sectionGap
            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: root.contentTopMargin
                Layout.leftMargin: SettingsMetrics.pageInset; Layout.rightMargin: SettingsMetrics.pageInset
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Online Accounts")
                    font.pixelSize: SettingsMetrics.titleSize; font.weight: SettingsMetrics.titleWeight
                    color: ShellTheme.onBackground
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.Heading
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Your accounts, securely connected. Sign in with your provider and keep the connection in your system keyring.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    objectName: "onlineAccountsError"
                    Layout.fillWidth: true
                    visible: root.errorText.length > 0
                    text: root.errorText
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.error
                    padding: 12
                    background: Rectangle { radius: 10; color: ShellTheme.errorContainer; border.color: ShellTheme.errorOutline }
                    Accessible.role: Accessible.AlertMessage
                }
                Label {
                    objectName: "onlineAccountsNotice"
                    Layout.fillWidth: true
                    visible: root.notice.length > 0
                    text: root.notice
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    Accessible.role: Accessible.StaticText
                }
                ShellButton {
                    objectName: "onlineAccountsReload"
                    visible: !root.serviceAvailable || !root.storeReady
                    text: qsTr("Reload accounts")
                    implicitHeight: 44
                    enabled: !root.busy
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                    onClicked: root.refreshRequested()
                }
            }
            Frame {
                Layout.fillWidth: true
                Layout.leftMargin: SettingsMetrics.pageInset; Layout.rightMargin: SettingsMetrics.pageInset
                visible: root.operation.length > 0 || root.busy
                padding: SettingsMetrics.sectionPadding
                background: SettingsSectionBackground {}
                contentItem: ColumnLayout {
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        BusyIndicator {
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 28
                            running: parent.visible && root.busy
                            Accessible.ignored: true
                        }
                        Label {
                            Layout.fillWidth: true
                            text: root.operation === "add" || root.operation === "reconnect"
                                || root.operation === "add-dropbox" || root.operation === "reconnect-dropbox"
                                || root.operation.indexOf("authorize-") === 0
                                ? qsTr("Continue in your browser") : qsTr("Account operation in progress")
                            font.weight: Font.DemiBold
                            color: ShellTheme.onSurface
                            wrapMode: Text.Wrap
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: root.cancelling ? qsTr("Finishing the account operation safely… A save that has already completed cannot be cancelled.")
                            : root.operation === "add" || root.operation === "reconnect"
                                || root.operation === "add-dropbox" || root.operation === "reconnect-dropbox"
                                || root.operation.indexOf("authorize-") === 0
                            ? qsTr("Finish signing in in your browser. Your provider handles passwords, passkeys and two-factor authentication. HyprShelld then verifies and securely saves the connection.")
                            : root.operation === "remove" ? qsTr("Removing the local account and its credential…")
                            : root.operation === "add-calendar-account" || root.operation === "reconnect-calendar-account" || root.operation === "connect-calendars"
                            ? qsTr("Checking the calendar connection and saving its app password securely in your keyring…")
                            : root.operation === "check-calendars" ? qsTr("Checking the calendar connection…")
                            : root.operation === "disconnect-calendars" ? qsTr("Removing only this account's Calendar authorization…")
                            : root.operation === "disconnect-email" ? qsTr("Removing only this account's Email authorization…")
                            : root.operation === "disconnect-files" ? qsTr("Removing only this account's Files authorization…")
                            : root.operation === "enable-calendar-sharing" || root.operation === "pause-calendar-sharing"
                            ? qsTr("Updating calendar sharing and waiting for the calendar service to acknowledge the change…")
                            : root.operation === "check" ? qsTr("Checking the account connection…")
                            : qsTr("Another account operation is in progress.")
                        color: ShellTheme.onSurface
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.StaticText
                    }
                    ShellButton {
                        objectName: "onlineAccountsCancelOperation"
                        visible: root.operation.length > 0 && root.operation !== "remove"
                            && root.operation !== "disconnect-calendars"
                            && root.operation !== "disconnect-email" && root.operation !== "disconnect-files"
                            && root.operation !== "enable-calendar-sharing" && root.operation !== "pause-calendar-sharing"
                        text: qsTr("Cancel")
                        implicitHeight: 44
                        enabled: !root.cancelling
                        onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                        onClicked: root.cancelRequested()
                    }
                }
            }
            Frame {
                Layout.fillWidth: true
                Layout.leftMargin: SettingsMetrics.pageInset; Layout.rightMargin: SettingsMetrics.pageInset
                padding: SettingsMetrics.sectionPadding
                background: SettingsSectionBackground {}
                contentItem: ColumnLayout {
                    spacing: Math.min(14, SettingsMetrics.rowGap)
                    RowLayout {
                        Layout.fillWidth: true
                        visible: root.accounts.length === 0
                        spacing: 10
                        Repeater {
                            model: ["nextcloud", "google", "microsoft", "fastmail", "dropbox"]
                            delegate: AccountProviderIcon {
                                required property string modelData
                                provider: modelData
                                Layout.preferredWidth: 40
                                Layout.preferredHeight: 40
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: root.accounts.length === 0 ? qsTr("Bring your accounts together") : qsTr("Your accounts")
                        color: ShellTheme.onSurface
                        font.pixelSize: SettingsMetrics.headingSize; font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: root.accounts.length === 0
                        text: root.serviceAvailable && root.storeReady
                            ? qsTr("Choose your provider, review access, then connect securely. Use browser sign-in or a provider-issued app password for supported calendars.")
                            : qsTr("Saved accounts cannot be read yet. Reload accounts when the service is available.")
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                    Repeater {
                        model: root.accounts
                        delegate: ShellItemDelegate {
                            id: accountRow
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            implicitHeight: Math.max(76, accountLabels.implicitHeight + 24)
                            padding: 12
                            checkable: true
                            checked: root.selectedAccountId === modelData.id
                            onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                            Accessible.name: qsTr("%1 account %2. %3").arg(root.providerName(modelData.provider)).arg(modelData.displayName || modelData.identity).arg(root.statusText(modelData.status))
                            onClicked: root.selectedAccountId = modelData.id
                            background: Rectangle {
                                radius: ControlMetrics.fieldRadius
                                color: accountRow.checked ? ShellTheme.primaryContainer : accountRow.hovered ? ShellTheme.surfaceHover : "transparent"
                                border.width: accountRow.activeFocus ? ControlMetrics.focusWidth
                                    : ControlMetrics.highContrast || (ControlMetrics.precise && accountRow.hovered) ? 1 : 0
                                border.color: SettingsMetrics.optionOutline(accountRow.activeFocus, accountRow.checked, accountRow.hovered)
                            }
                            contentItem: RowLayout {
                                spacing: 12
                                AccountProviderIcon {
                                    provider: accountRow.modelData.provider
                                    Layout.preferredWidth: 40
                                    Layout.preferredHeight: 40
                                }
                                ColumnLayout {
                                    id: accountLabels
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 4
                                    Label {
                                        Layout.fillWidth: true
                                        text: accountRow.modelData.displayName || accountRow.modelData.identity
                                        textFormat: Text.PlainText
                                        color: accountRow.checked ? ShellTheme.primaryContainerForeground : ShellTheme.onSurface
                                        elide: Text.ElideRight
                                        font.weight: Font.DemiBold
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: root.providerName(accountRow.modelData.provider) + " · " + root.statusText(accountRow.modelData.status)
                                        textFormat: Text.PlainText
                                        color: accountRow.checked ? ShellTheme.primaryContainerForeground : ShellTheme.onSurfaceMuted
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                        }
                    }
                    ShellButton {
                        objectName: "onlineAccountsAdd"
                        text: qsTr("Add account")
                        implicitHeight: 44
                        enabled: root.controlsEnabled
                        onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                        highlighted: true
                        onClicked: root.openAdd("")
                    }
                    ShellButton {
                        objectName: "onlineAccountsContactsManage"
                        visible: !!root.contactAccounts
                        enabled: root.controlsEnabled
                        text: contactsDialog.accounts.length
                            ? qsTr("Contacts accounts (%1)…").arg(contactsDialog.accounts.length)
                            : qsTr("Add Contacts account…")
                        onClicked: contactsDialog.openFor(null)
                        onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                    }
                    Label {
                        objectName: "onlineAccountsEmptyState"
                        Layout.fillWidth: true
                        visible: root.accounts.length === 0 && contactsDialog.accounts.length === 0
                        text: qsTr("No accounts connected yet. Calendar sharing is a separate opt-in. You can add Email and Files connections here, but no mail app, file app, mount, sync, transfer, or indexing starts automatically.")
                        font.pixelSize: 12
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                }
            }
            Frame {
                objectName: "onlineAccountsDetails"
                Layout.fillWidth: true
                Layout.leftMargin: SettingsMetrics.pageInset; Layout.rightMargin: SettingsMetrics.pageInset
                visible: root.selectedAccount !== null
                padding: SettingsMetrics.sectionPadding
                background: SettingsSectionBackground {}
                contentItem: ColumnLayout {
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        AccountProviderIcon {
                            provider: root.selectedAccount ? root.selectedAccount.provider : ""
                            Layout.preferredWidth: 40
                            Layout.preferredHeight: 40
                        }
                        Label {
                            Layout.fillWidth: true
                            text: root.selectedAccount ? qsTr("%1 account").arg(root.providerName(root.selectedAccount.provider)) : ""
                            font.pixelSize: SettingsMetrics.headingSize; font.weight: Font.DemiBold
                            color: ShellTheme.onSurface
                            wrapMode: Text.Wrap
                            Accessible.role: Accessible.Heading
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Services")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.Heading
                    }
                    GridLayout {
                        id: servicesGrid
                        objectName: "onlineAccountsServicesGrid"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        columns: width >= 600 ? 2 : 1
                        rowSpacing: 12
                        columnSpacing: 12

                        AccountServiceCard {
                            objectName: "onlineAccountsCalendars"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            Layout.columnSpan: servicesGrid.columns
                            title: qsTr("Calendar")
                            iconName: "calendar"
                            statusText: root.serviceStatusText(root.selectedCalendarService, "calendar")
                            statusTone: root.serviceStatusTone(root.selectedCalendarService)
                            summaryText: root.calendarServiceSummary(root.selectedAccount, root.selectedCalendarService)
                            statusObjectName: "onlineAccountsCalendarStatus"
                            summaryObjectName: "onlineAccountsCalendarServiceSummary"

                            Label {
                                objectName: "onlineAccountsCalendarSummary"
                                Layout.fillWidth: true
                                visible: root.calendarCollections(root.selectedAccount).length > 0
                                text: {
                                    const calendars = root.calendarCollections(root.selectedAccount);
                                    return calendars.length > 0 ? qsTr("%n calendar(s) discovered. Sharing is separate from connection validation.", "", calendars.length) : "";
                                }
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                            }
                            Repeater {
                                model: root.calendarCollections(root.selectedAccount)
                                delegate: Label {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    text: modelData.displayName || qsTr("Unnamed calendar")
                                    textFormat: Text.PlainText
                                    color: ShellTheme.onSurface
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                            Label {
                                objectName: "onlineAccountsCalendarApiAccess"
                                Layout.fillWidth: true
                                visible: Boolean(root.selectedAccount && root.providerApi(root.selectedAccount.calendar))
                                text: root.selectedAccount && root.providerApi(root.selectedAccount.calendar)
                                    ? qsTr("Provider API · %1 access · no events retrieved").arg(root.authorizedOperationsText(root.selectedAccount.calendar)) : ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                            }
                            Label {
                                objectName: "onlineAccountsEmaildPolicy"
                                Layout.fillWidth: true
                                visible: Boolean(root.emailConsumerAvailable && root.selectedAccount
                                    && root.selectedAccount.email && root.selectedEmailService)
                                text: {
                                    const service = root.selectedEmailService;
                                    if (!root.emaildComponentAvailable)
                                        return qsTr("Emaild component status unavailable · account permission unchanged");
                                    if (!root.emaildComponentEnabled)
                                        return qsTr("Emaild component off · enable it under Components");
                                    if (!service || service.activationState === "off")
                                        return qsTr("Emaild · off by default · mailbox metadata not requested");
                                    if (service.activationState === "off-retained")
                                        return qsTr("Emaild · off · local mail data retained");
                                    if (service.activationState === "paused")
                                        return qsTr("Emaild · paused safely");
                                    if (service.activationState === "pausing")
                                        return qsTr("Emaild · pausing safely");
                                    if (service.activationState === "pause-unconfirmed")
                                        return qsTr("Emaild · fail-closed · pause not confirmed · retry required");
                                    return service.backgroundEnabled
                                        ? qsTr("Emaild · enabled · background operation allowed")
                                        : qsTr("Emaild · enabled · foreground only");
                                }
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                            ShellCheckBox {
                                id: emaildBackgroundPolicy
                                objectName: "onlineAccountsEmaildBackground"
                                Layout.fillWidth: true
                                visible: Boolean(root.emailConsumerAvailable && root.selectedEmailService
                                    && root.selectedEmailService.activationState === "active")
                                text: qsTr("Allow Emaild to run in the background")
                                checked: Boolean(root.selectedEmailService
                                    && root.selectedEmailService.backgroundEnabled)
                                enabled: root.selectedUsable && root.emaildActivationAllowed
                                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                onClicked: if (enabled) root.emailConsumerStateRequested(
                                    root.selectedAccountId, "active", checked)
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: emaildBackgroundPolicy.visible
                                text: qsTr("Send Later needs background access. Turning it off pauses scheduled sends for review. Mail checks stay manual until you choose an interval in Emaild → Preferences → Background sync.")
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                visible: Boolean(root.emailConsumerAvailable && root.selectedAccount
                                    && root.selectedAccount.email && root.selectedEmailService)
                                ShellButton {
                                    objectName: "onlineAccountsEmaildEnable"
                                    visible: Boolean(root.selectedEmailService
                                        && root.selectedEmailService.activationState !== "active"
                                        && root.selectedEmailService.activationState !== "pausing")
                                    text: root.selectedEmailService
                                        && (root.selectedEmailService.activationState === "paused"
                                            || root.selectedEmailService.activationState === "pause-unconfirmed")
                                        ? qsTr("Resume in Emaild") : qsTr("Enable in Emaild")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable && root.emaildActivationAllowed
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.emailConsumerStateRequested(
                                        root.selectedAccountId, "active", false)
                                }
                                ShellButton {
                                    objectName: "onlineAccountsEmaildPause"
                                    visible: Boolean(root.selectedEmailService
                                        && (root.selectedEmailService.activationState === "active"
                                            || root.selectedEmailService.activationState === "pause-unconfirmed"))
                                    text: root.selectedEmailService
                                        && root.selectedEmailService.activationState === "pause-unconfirmed"
                                        ? qsTr("Retry pause") : qsTr("Pause Emaild")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable && root.emaildActivationAllowed
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.emailConsumerStateRequested(
                                        root.selectedAccountId, "paused", false)
                                }
                                ShellButton {
                                    objectName: "onlineAccountsEmaildRemove"
                                    visible: Boolean(root.selectedEmailService
                                        && root.selectedEmailService.activationState !== "off"
                                        && root.selectedEmailService.activationState !== "pausing")
                                    text: root.selectedEmailService
                                        && root.selectedEmailService.activationState === "off-retained"
                                        ? qsTr("Retry safe removal") : qsTr("Remove from Emaild")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable && root.emaildActivationAllowed
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.emailConsumerStateRequested(
                                        root.selectedAccountId, "off", false)
                                }
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                ShellButton {
                                    objectName: "onlineAccountsCalendarConnect"
                                    visible: Boolean(root.selectedAccount && !root.selectedAccount.calendarOnly
                                        && (root.selectedAccount.provider === "nextcloud" || root.selectedAccount.provider === "fastmail"
                                            || root.browserService(root.selectedAccount, "calendar")))
                                    text: root.selectedAccount && root.selectedAccount.calendar ? qsTr("Reauthorize Calendar") : qsTr("Connect Calendar")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable && (root.browserService(root.selectedAccount, "calendar")
                                        ? root.selectedCalendarService && root.selectedCalendarService.readiness === "ready"
                                        : root.caldavAvailable)
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: {
                                        if (root.browserService(root.selectedAccount, "calendar")) root.openServiceAuthorization("calendar");
                                        else root.openCalendars();
                                    }
                                }
                                ShellButton {
                                    objectName: "onlineAccountsCalendarCheck"
                                    visible: Boolean(root.selectedAccount && root.selectedAccount.calendar)
                                    text: qsTr("Check calendars")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable && (root.providerApi(root.selectedAccount.calendar) || root.caldavAvailable)
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.calendarsCheckRequested(root.selectedAccountId)
                                }
                                ShellButton {
                                    objectName: "onlineAccountsCalendarDisconnect"
                                    visible: Boolean(root.selectedAccount && root.providerApi(root.selectedAccount.calendar)
                                        && !root.selectedAccount.calendarOnly)
                                    text: qsTr("Disconnect")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.requestServiceDisconnect("calendar")
                                }
                            }
                            Label {
                                objectName: "onlineAccountsSharingStatus"
                                Layout.fillWidth: true
                                visible: root.calendarCollections(root.selectedAccount).length > 0
                                text: root.selectedAccount && root.selectedAccount.calendarSharing
                                    ? root.sharingStatusText(root.selectedAccount.calendarSharing.status)
                                    : root.sharingStatusText("off")
                                color: ShellTheme.onSurface
                                wrapMode: Text.Wrap
                                Accessible.role: Accessible.StaticText
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: root.calendarCollections(root.selectedAccount).length > 0
                                text: root.calendarSharingAvailable
                                    ? qsTr("Shared calendars can be used by Calendard and compatible apps on this computer. Disabling Calendard does not pause account sharing.")
                                    : qsTr("Calendar sharing is unavailable in this service. Calendar connection checks remain available.")
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                visible: Boolean(root.calendarCollections(root.selectedAccount).length > 0
                                    && root.calendarSharingAvailable)
                                ShellButton {
                                    objectName: "onlineAccountsSharingEnable"
                                    visible: {
                                        const sharing = root.selectedAccount ? root.selectedAccount.calendarSharing : null;
                                        return !sharing || (["starting", "pausing", "pause-unconfirmed"].indexOf(sharing.status) < 0
                                            && (!sharing.enabled || sharing.status !== "active"));
                                    }
                                    text: root.selectedAccount && root.selectedAccount.calendarSharing && root.selectedAccount.calendarSharing.enabled
                                        ? qsTr("Retry calendar sharing") : qsTr("Enable calendar sharing")
                                    implicitHeight: 44
                                    enabled: root.sharingAllowed(root.selectedAccountId)
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: root.openSharing(true)
                                }
                                ShellButton {
                                    objectName: "onlineAccountsSharingPause"
                                    visible: Boolean(root.selectedAccount && root.selectedAccount.calendarSharing
                                        && (root.selectedAccount.calendarSharing.enabled || root.selectedAccount.calendarSharing.status === "pause-unconfirmed"))
                                    text: root.selectedAccount && root.selectedAccount.calendarSharing && root.selectedAccount.calendarSharing.status === "pause-unconfirmed"
                                        ? qsTr("Retry pause") : qsTr("Pause calendar sharing")
                                    implicitHeight: 44
                                    enabled: root.sharingAllowed(root.selectedAccountId)
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: root.openSharing(false)
                                }
                            }
                        }

                        AccountServiceCard {
                            objectName: "onlineAccountsEmailService"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            title: qsTr("Email")
                            iconName: "email"
                            statusText: root.serviceStatusText(root.selectedEmailService, "email")
                            statusTone: root.serviceStatusTone(root.selectedEmailService)
                            summaryText: root.emailServiceSummary(root.selectedAccount, root.selectedEmailService)

                            Label {
                                objectName: "onlineAccountsEmailIncoming"
                                Layout.fillWidth: true
                                visible: Boolean(root.selectedAccount && root.selectedAccount.email && root.selectedAccount.email.incoming)
                                text: root.selectedAccount && root.selectedAccount.email && root.selectedAccount.email.incoming
                                    ? qsTr("Incoming · %1").arg(root.mailEndpointText(root.selectedAccount.email.incoming)) : ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurface
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                objectName: "onlineAccountsEmailOutgoing"
                                Layout.fillWidth: true
                                visible: Boolean(root.selectedAccount && root.selectedAccount.email && root.selectedAccount.email.outgoing)
                                text: root.selectedAccount && root.selectedAccount.email && root.selectedAccount.email.outgoing
                                    ? qsTr("Outgoing · %1").arg(root.mailEndpointText(root.selectedAccount.email.outgoing)) : ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurface
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                objectName: "onlineAccountsFastmailNotesHint"
                                Layout.fillWidth: true
                                visible: root.selectedAccount?.provider === "fastmail" && root.standardsAvailable
                                    && (!root.fastmailNotes || !!root.notesAccess.enabled)
                                text: root.fastmailNotes
                                    ? qsTr("Replacing or disconnecting this Email connection turns off Notes access. Pausing Emaild leaves Notes available.")
                                    : qsTr("For Notes, add Fastmail using Email and a mail app password, then turn on Notes for that account. Browser sign-in alone cannot access Notes.")
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: Boolean(root.selectedAccount && root.selectedAccount.email)
                                text: root.selectedAccount && root.officialCompanion(root.selectedAccount.email)
                                    ? qsTr("Official companion · local Bridge authentication only · no messages retrieved or sent")
                                    : root.selectedAccount && root.providerApi(root.selectedAccount.email)
                                    ? qsTr("Provider API · %1 access · no messages retrieved or sent").arg(root.authorizedOperationsText(root.selectedAccount.email))
                                    : qsTr("Authentication only · messages were not downloaded and no test mail was sent")
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                visible: root.serviceImplemented(root.selectedEmailService)
                                ShellButton {
                                    objectName: "onlineAccountsEmailConnect"
                                    text: root.selectedAccount && root.selectedAccount.email
                                        ? root.officialCompanion(root.selectedAccount.email) ? qsTr("Relink Bridge") : qsTr("Reauthorize Email")
                                        : qsTr("Connect Email")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable && (!root.browserService(root.selectedAccount, "email")
                                        || (root.selectedEmailService && root.selectedEmailService.readiness === "ready"))
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) {
                                        if (root.browserService(root.selectedAccount, "email")) root.openServiceAuthorization("email");
                                        else root.openEmail(root.selectedAccount);
                                    }
                                }
                                ShellButton {
                                    objectName: "onlineAccountsEmailCheck"
                                    visible: Boolean(root.selectedAccount && root.selectedAccount.email)
                                    text: qsTr("Check email")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.emailCheckRequested(root.selectedAccountId)
                                }
                                ShellButton {
                                    objectName: "onlineAccountsEmailDisconnect"
                                    visible: Boolean(root.selectedAccount && root.selectedAccount.email)
                                    text: qsTr("Disconnect")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.requestServiceDisconnect("email")
                                }
                            }
                        }

                        AccountServiceCard {
                            objectName: "onlineAccountsFilesService"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            title: root.selectedAccount && root.selectedAccount.provider === "icloud"
                                && root.experimentalServicesAvailable ? qsTr("iCloud Drive") : qsTr("Files")
                            badgeText: root.selectedAccount && root.selectedAccount.provider === "icloud"
                                && root.experimentalServicesAvailable ? qsTr("Experimental") : ""
                            iconName: "files"
                            statusText: root.serviceStatusText(root.selectedFilesService, "files")
                            statusTone: root.driveIssue ? "warning" : root.serviceStatusTone(root.selectedFilesService)
                            summaryText: root.filesServiceSummary(root.selectedAccount, root.selectedFilesService)

                            Label {
                                objectName: "onlineAccountsFilesRoot"
                                Layout.fillWidth: true
                                visible: Boolean(root.selectedAccount && root.selectedAccount.files && !root.driveIssue)
                                text: root.selectedAccount && root.selectedAccount.files
                                    ? root.experimentalAdapter(root.selectedAccount.files)
                                        ? (root.selectedAccount.files.displayName || qsTr("iCloud Drive session"))
                                        : root.officialCompanion(root.selectedAccount.files)
                                        ? (root.selectedAccount.files.displayName || qsTr("Proton Drive CLI session"))
                                        : root.providerApi(root.selectedAccount.files)
                                        ? (root.selectedAccount.files.displayName || qsTr("Provider Files root"))
                                        : (root.selectedAccount.files.displayName
                                            ? qsTr("%1 · %2").arg(root.selectedAccount.files.displayName).arg(root.selectedAccount.files.root)
                                            : root.selectedAccount.files.root) : ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurface
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                objectName: "onlineAccountsFilesCapabilities"
                                Layout.fillWidth: true
                                visible: Boolean(root.selectedAccount && root.selectedAccount.files && !root.driveIssue)
                                text: {
                                    const files = root.selectedAccount ? root.selectedAccount.files : null;
                                    if (!files) return "";
                                    if (root.experimentalAdapter(files))
                                        return qsTr("Experimental adapter · rclone 1.75.1 · Drive service/session validation only · no file access");
                                    if (root.officialCompanion(files))
                                        return qsTr("Official CLI · bounded root validation only · one session per Linux user");
                                    if (root.providerApi(files))
                                        return root.selectedDrive
                                            ? qsTr("Provider permissions · %1").arg(root.authorizedOperationsText(files))
                                            : qsTr("Provider API access: %1 · bounded metadata validation only").arg(root.authorizedOperationsText(files));
                                    const capabilities = files.davCompliance && files.davCompliance.length > 0
                                        ? files.davCompliance.join(", ") : qsTr("No DAV capability labels reported");
                                    return qsTr("Advertised WebDAV capabilities: %1").arg(capabilities);
                                }
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                objectName: "onlineAccountsFilesQuota"
                                Layout.fillWidth: true
                                visible: root.selectedAccount && root.selectedAccount.files
                                    ? root.filesQuotaText(root.selectedAccount.files).length > 0 : false
                                text: root.selectedAccount && root.selectedAccount.files
                                    ? root.filesQuotaText(root.selectedAccount.files) : ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                            ShellCheckBox {
                                objectName: "onlineAccountsShowDrive"
                                Layout.fillWidth: true
                                visible: !!root.selectedDrive
                                enabled: root.selectedUsable && !root.savingDriveAccess
                                    && (checked || (root.filesEnabled && !root.driveIssue))
                                text: qsTr("Show in Files")
                                checked: !!root.selectedDrive?.visible
                                nextCheckState: function() { return checkState; }
                                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                onClicked: if (enabled && root.selectedDrive)
                                    root.driveVisibilityRequested(root.selectedAccountId,
                                        root.selectedDrive.revision, !root.selectedDrive.visible)
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: root.driveAccessError.length > 0
                                text: root.driveAccessError
                                textFormat: Text.PlainText
                                color: ShellTheme.error
                                wrapMode: Text.Wrap
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                visible: root.serviceImplemented(root.selectedFilesService)
                                ShellButton {
                                    objectName: "onlineAccountsFilesOpen"
                                    text: root.selectedAccount && root.selectedAccount.files
                                        ? root.experimentalAdapter(root.selectedAccount.files) ? qsTr("Reconnect iCloud Drive")
                                            : root.officialCompanion(root.selectedAccount.files) ? qsTr("Relink CLI") : qsTr("Reauthorize Files")
                                        : root.selectedAccount && root.selectedAccount.provider === "icloud"
                                            && root.experimentalServicesAvailable ? qsTr("Connect iCloud Drive") : qsTr("Connect Files")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable && (!root.browserService(root.selectedAccount, "files")
                                        || (root.selectedFilesService && root.selectedFilesService.readiness === "ready"))
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) {
                                        if (root.browserService(root.selectedAccount, "files")) root.openServiceAuthorization("files");
                                        else root.openFiles(root.selectedAccount);
                                    }
                                }
                                ShellButton {
                                    objectName: "onlineAccountsFilesCheck"
                                    visible: Boolean(root.selectedAccount && root.selectedAccount.files)
                                    text: root.selectedAccount && root.selectedAccount.provider === "icloud"
                                        ? qsTr("Check Drive session") : qsTr("Check files")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable && (!root.selectedAccount
                                        || root.selectedAccount.provider !== "icloud"
                                        || (root.selectedFilesService
                                            && root.selectedFilesService.readiness === "ready"))
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.filesCheckRequested(root.selectedAccountId)
                                }
                                ShellButton {
                                    objectName: "onlineAccountsFilesDisconnect"
                                    visible: Boolean(root.selectedAccount && root.selectedAccount.files)
                                    text: qsTr("Disconnect")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.requestServiceDisconnect("files")
                                }
                            }
                        }

                        AccountServiceCard {
                            objectName: "onlineAccountsContacts"
                            visible: root.canLinkContacts
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            Layout.columnSpan: servicesGrid.columns
                            title: qsTr("Contacts")
                            iconName: "contacts"
                            statusText: !contactsDialog.loaded ? qsTr("Unavailable")
                                : !root.contactAccount ? qsTr("Not connected")
                                : root.contactAccount.reconnectRequired ? qsTr("Reconnect required")
                                : root.contactAccount.paused ? qsTr("Paused") : qsTr("Connected")
                            statusTone: root.contactAccount?.reconnectRequired ? "warning"
                                : root.contactAccount && !root.contactAccount.paused ? "positive" : "neutral"
                            summaryText: root.contactAccount
                                ? qsTr("Sync selected address books in Contacts. Disconnect Contacts before removing this account.")
                                : qsTr("Authorize Contacts separately and choose address books to sync.")
                            ShellButton {
                                objectName: "onlineAccountsContactsConnect"
                                text: root.contactAccount ? qsTr("Choose address books…") : qsTr("Connect Contacts…")
                                enabled: root.selectedUsable && contactsDialog.ready
                                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                onClicked: contactsDialog.openFor(root.selectedAccount)
                            }
                        }

                        AccountServiceCard {
                            objectName: "onlineAccountsNotes"
                            visible: root.notesIdentity && (!!root.notesAccess.revision
                                || root.savingNotesAccess || root.notesAccessError.length > 0)
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            Layout.columnSpan: servicesGrid.columns
                            title: qsTr("Notes")
                            iconName: "notes"
                            statusText: root.savingNotesAccess ? qsTr("Saving…")
                                : !root.notesAccess.revision ? qsTr("Access unavailable")
                                : root.notesAccess.enabled ? qsTr("Access allowed") : qsTr("Off")
                            statusTone: root.notesAccess.enabled ? "positive" : "neutral"
                            summaryText: !root.notepaddEnabled
                                ? qsTr("Enable Notepadd under Components to sync notes. You can still turn off access here.")
                                : root.notesReconnect
                                ? root.fastmailNotes
                                    ? qsTr("Reconnect Email before enabling Fastmail Notes.")
                                    : qsTr("Reconnect this account before enabling Notes again.")
                                : root.fastmailNotes
                                ? root.notesAccess.enabled
                                    ? qsTr("Open Notepadd to view Fastmail notes and publish new text copies. Originals stay unchanged.")
                                    : qsTr("Read Fastmail notes offline and publish new text notes from Notepadd. Emaild can stay off.")
                                : root.notesAccess.enabled
                                ? qsTr("Open Notepadd to check sync progress. Scratch Pad and local notes stay on this computer.")
                                : qsTr("Sync this account’s notes with Notepadd. Your server needs the Nextcloud Notes app. Files access is separate.")
                            Label {
                                objectName: "onlineAccountsNotesError"
                                Layout.fillWidth: true
                                visible: root.notesAccessError.length > 0
                                text: root.notesAccessError
                                textFormat: Text.PlainText
                                color: ShellTheme.error
                                wrapMode: Text.Wrap
                                Accessible.role: Accessible.AlertMessage
                            }
                            ShellButton {
                                objectName: "onlineAccountsNotesChange"
                                text: root.notesAccess.enabled ? qsTr("Turn off Notes…") : qsTr("Turn on Notes…")
                                visible: !!root.notesAccess.revision
                                enabled: root.canChangeNotes
                                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                onClicked: if (enabled) {
                                    notesDialog.accountId = root.selectedAccountId;
                                    notesDialog.identity = notesDialog.currentIdentity;
                                    notesDialog.revision = root.notesAccess.revision;
                                    notesDialog.enableSync = !root.notesAccess.enabled;
                                    notesDialog.open();
                                }
                            }
                            ShellButton {
                                objectName: "onlineAccountsNotesReload"
                                text: qsTr("Reload accounts")
                                visible: !root.notesAccess.revision && !root.savingNotesAccess
                                enabled: root.selectedUsable
                                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                onClicked: root.refreshRequested()
                            }
                        }

                        AccountServiceCard {
                            objectName: "onlineAccountsSecurity"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            Layout.columnSpan: servicesGrid.columns
                            title: qsTr("Security & connection")
                            iconName: "security"
                            statusText: root.selectedAccount ? root.statusText(root.selectedAccount.status) : ""
                            statusTone: root.selectedAccount && root.selectedAccount.status === "connected" ? "positive"
                                : root.selectedAccount && (["offline", "reconnect-required", "vault-locked", "removal-pending", "cleanup-required", "storage-error"].indexOf(root.selectedAccount.status) >= 0)
                                ? "warning" : "info"
                            summaryText: qsTr("Account identity and service access are checked independently. Retained credentials stay in your system keyring.")

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Provider: %1").arg(root.selectedAccount ? root.providerName(root.selectedAccount.provider) : "")
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurface
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                objectName: "onlineAccountsEmail"
                                Layout.fillWidth: true
                                visible: root.selectedAccount !== null && (root.selectedAccount.provider === "google" || root.selectedAccount.provider === "microsoft")
                                text: root.selectedAccount && root.selectedAccount.provider === "microsoft"
                                    ? root.selectedAccount.displayName ? qsTr("Account label reported by Microsoft: %1").arg(root.selectedAccount.displayName)
                                        : qsTr("Microsoft did not provide an account label.")
                                    : root.selectedAccount && root.selectedAccount.provider === "google"
                                    ? root.selectedAccount.displayName
                                        ? (root.selectedAccount.emailVerified ? qsTr("Email verified by Google: %1") : qsTr("Email reported by Google: %1")).arg(root.selectedAccount.displayName)
                                        : qsTr("Google did not provide an email label.")
                                    : ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurface
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                objectName: "onlineAccountsIdentity"
                                Layout.fillWidth: true
                                text: root.selectedAccount ? (root.selectedAccount.calendarOnly ? qsTr("Calendar principal: %1")
                                    : root.selectedAccount.provider === "fastmail" && root.selectedAccount.server ? qsTr("Fastmail personal account ID: %1")
                                    : root.selectedAccount.provider === "dropbox" ? qsTr("Dropbox account ID: %1")
                                    : root.selectedAccount.provider === "proton" && root.officialCompanion(root.selectedAccount.files)
                                        ? qsTr("Remote account identity: unavailable from the official CLI (%1)")
                                    : root.selectedAccount.provider === "microsoft" ? qsTr("Microsoft account ID: %1")
                                    : root.selectedAccount.provider === "google" ? qsTr("Google account ID: %1") : qsTr("Account ID: %1")).arg(root.selectedAccount.identity) : ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurface
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                objectName: "onlineAccountsServer"
                                Layout.fillWidth: true
                                visible: Boolean(root.selectedAccount && root.selectedAccount.server)
                                text: root.selectedAccount ? qsTr("Server: %1").arg(root.selectedAccount.server) : ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurface
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                objectName: "onlineAccountsConnectionMethod"
                                Layout.fillWidth: true
                                text: root.selectedAccount ? qsTr("Connection method: %1").arg(root.connectionMethodText(root.selectedAccount)) : ""
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                            }
                            Label {
                                objectName: "onlineAccountsCompanionVersion"
                                Layout.fillWidth: true
                                readonly property var companion: root.selectedAccount
                                    ? root.officialCompanion(root.selectedAccount.email) ? root.selectedAccount.email
                                        : root.officialCompanion(root.selectedAccount.files) ? root.selectedAccount.files : null
                                    : null
                                visible: companion !== null
                                text: companion ? qsTr("Qualified companion: %1 %2 · Linux user %3 · session slot %4")
                                    .arg(companion.displayName || companion.companionId)
                                    .arg(companion.version).arg(companion.sessionOwnerUid).arg(companion.sessionSlot) : ""
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                objectName: "onlineAccountsSecretStorage"
                                Layout.fillWidth: true
                                text: root.selectedAccount && root.selectedAccount.provider === "proton"
                                    && root.officialCompanion(root.selectedAccount.files)
                                    ? qsTr("Secret storage: Proton Drive CLI keyring (owned by the companion)")
                                    : root.selectedAccount && root.selectedAccount.provider === "proton"
                                        && root.officialCompanion(root.selectedAccount.email)
                                    ? qsTr("Secret storage: Bridge cloud session plus HyprShelld keyring for its generated local password")
                                    : qsTr("Secret storage: System keyring")
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                            }
                            Label {
                                objectName: "onlineAccountsLastChecked"
                                Layout.fillWidth: true
                                text: root.selectedAccount && root.selectedAccount.lastChecked
                                    ? qsTr("Last verified: %1").arg(ShellTime.formatDateTime(new Date(root.selectedAccount.lastChecked)))
                                    : qsTr("No successful verification recorded.")
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 8
                                ShellButton {
                                    objectName: "onlineAccountsCheck"
                                    visible: Boolean(root.selectedAccount && !root.selectedAccount.calendarOnly)
                                    text: qsTr("Check connection")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: if (enabled) root.checkRequested(root.selectedAccountId)
                                }
                                ShellButton {
                                    objectName: "onlineAccountsReconnect"
                                    visible: Boolean(root.selectedAccount && (root.selectedAccount.server
                                        || Boolean(root.selectedAccount.email) !== Boolean(root.selectedAccount.files)))
                                    text: qsTr("Reconnect")
                                    implicitHeight: 44
                                    enabled: root.selectedUsable
                                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                    onClicked: {
                                        if (!root.selectedAccount) return;
                                        if (!root.selectedAccount.server && root.selectedAccount.email)
                                            root.openEmail(root.selectedAccount);
                                        else if (!root.selectedAccount.server && root.selectedAccount.files)
                                            root.openFiles(root.selectedAccount);
                                        else root.openAdd(root.selectedAccountId);
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                objectName: "onlineAccountsValidationMeaning"
                                text: root.selectedAccount && root.selectedAccount.calendarOnly
                                    ? qsTr("This connection verifies access to the provider's CalDAV calendar collection, not an OIDC identity or verified email address. Use Check calendars in the Calendar card to validate it.")
                                    : root.selectedAccount && root.selectedAccount.provider === "proton"
                                    ? root.officialCompanion(root.selectedAccount.files)
                                        ? qsTr("Check connection qualifies the official CLI and its current-user session with one bounded root request. The CLI does not expose a stable account identity, so this entry is deliberately not merged with Proton Mail.")
                                        : qsTr("Check connection qualifies Bridge, its pinned local certificate, and both local mail endpoints. It does not inspect Bridge's cloud token or read or send mail.")
                                    : root.selectedAccount && !root.selectedAccount.server
                                        && (root.selectedAccount.email || root.selectedAccount.files)
                                    ? qsTr("Connection checks authenticate only to the saved standards-based endpoints. Email checks do not read or send messages; Files checks read only root metadata and never list or transfer files.")
                                    : root.selectedAccount && root.selectedAccount.provider === "dropbox"
                                    ? qsTr("Check connection validates the saved Dropbox identity and a bounded Files metadata cursor. It does not list, download or modify files.")
                                    : root.selectedAccount && root.selectedAccount.provider === "fastmail"
                                    ? qsTr("Check connection validates your Fastmail session and its personal account ID, not an OIDC identity or a verified email address. No Calendar, Mail or Files data is requested. Fastmail replaces its refresh credential on each check; interrupted or unconfirmed renewal requires Reconnect.")
                                    : qsTr("Check connection verifies your account identity, not Calendar, Mail or Files access. A saved connection may need a keyring unlock or fresh authorization after a restart.")
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                            }
                            Label {
                                objectName: "onlineAccountsAccessManagement"
                                Layout.fillWidth: true
                                text: root.selectedAccount && !root.selectedAccount.server
                                        && root.selectedAccount.provider === "proton"
                                    ? root.officialCompanion(root.selectedAccount.files)
                                        ? qsTr("Removing or unlinking this entry never runs Proton Drive logout, clears its cache, deletes its keyring entry, or changes remote files. Manage the CLI session separately.")
                                        : qsTr("Removing or unlinking this entry deletes only HyprShelld's local Bridge password and metadata. It never logs out, stops, disables, or deletes Bridge state.")
                                    : root.selectedAccount && !root.selectedAccount.server
                                        && (root.selectedAccount.email || root.selectedAccount.files)
                                    ? qsTr("Removing this local connection deletes its dedicated credentials from the system keyring. It does not delete provider mail or files. Revoke the app password in your provider's security settings to remove provider-side access.")
                                    : root.selectedAccount && root.selectedAccount.calendarOnly
                                    ? qsTr("Removing this connection deletes its locally retained app password, not your provider account or remote calendars. Revoke the app password in your provider's security settings to remove remote access.")
                                    : root.selectedAccount && root.selectedAccount.provider === "fastmail" && root.selectedAccount.calendar
                                    ? qsTr("To revoke all access at Fastmail, remove HyprShelld's authorization from connected apps and separately revoke the calendar app password in your Fastmail security settings. Removing it here only removes the local connection and retained credentials; it does not sign your browser out.")
                                    : root.selectedAccount && root.selectedAccount.provider === "fastmail"
                                    ? qsTr("To revoke access at Fastmail, review connected apps in your Fastmail account settings and remove HyprShelld's authorization. Removing it here only removes the local connection; it does not sign your browser out.")
                                    : root.selectedAccount && root.selectedAccount.provider === "google"
                                    ? qsTr("To revoke access at Google, review HyprShelld in your Google Account's linked apps and remove its access. Removing it here only removes the local connection; it does not sign your browser out.")
                                    : root.selectedAccount && root.selectedAccount.provider === "microsoft"
                                    ? qsTr("To revoke access at Microsoft, review HyprShelld in your account's app permissions. Work or school accounts may require your administrator's help. Removing it here only removes the local connection; it does not sign your browser out.")
                                    : root.selectedAccount && root.selectedAccount.provider === "dropbox"
                                    ? qsTr("To revoke access at Dropbox, remove HyprShelld from connected apps in your Dropbox security settings. Removing it here only removes the local connection and retained credential; it does not delete files or sign your browser out.")
                                    : qsTr("To revoke access on the server, open your Nextcloud personal settings → Security → Devices & sessions and remove this app's credential. Removing it here only removes the local connection; it does not sign your browser out.")
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                            }
                            ShellButton {
                                objectName: "onlineAccountsRemove"
                                text: root.selectedAccount && root.selectedAccount.removalPending ? qsTr("Retry removal") : qsTr("Remove from this computer")
                                implicitHeight: 44
                                enabled: root.controlsEnabled && root.selectedAccount !== null && !root.selectedAccount.busy
                                    && !root.contactAccount
                                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                                onClicked: {
                                    if (!enabled) return;
                                    removeDialog.accountId = root.selectedAccountId;
                                    removeDialog.open();
                                }
                            }
                        }
                    }
                }
            }
            Item { Layout.preferredHeight: 10 }
        }
    }

    SettingsDialog {
        id: addDialog
        objectName: "onlineAccountsAddDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(620, Math.max(280, parent ? parent.width - 32 : 620))
        height: Math.min(660, Math.max(280, parent ? parent.height - 32 : 660))
        padding: 20
        font.family: ShellTheme.fontFamily
        modal: true
        closePolicy: Popup.CloseOnEscape
        property string reconnectId: ""
        property string calendarAccountId: ""
        property bool reviewing: false
        property string selectedKind: "account"
        readonly property bool fastmailCalendar: fastmail && selectedKind === "calendar"
        readonly property bool google: providerPicker.currentProvider === "google"
        readonly property bool microsoft: providerPicker.currentProvider === "microsoft"
        readonly property bool fastmail: providerPicker.currentProvider === "fastmail"
        readonly property bool dropbox: providerPicker.currentProvider === "dropbox"
        readonly property bool proton: providerPicker.currentProvider === "proton"
        readonly property bool caldav: selectedKind === "calendar"
        readonly property bool customServer: caldav
            && (providerPicker.currentProvider === "caldav" || providerPicker.currentProvider === "custom")
        readonly property bool browserProvider: (selectedKind === "account"
            && (google || microsoft || fastmail)) || (dropbox && selectedKind === "files")
        readonly property string appPasswordHelpUrl: providerPicker.currentProvider === "icloud" ? "https://support.apple.com/en-us/102654"
            : providerPicker.currentProvider === "yahoo" ? "https://help.yahoo.com/kb/technical-support/generate-password-access-yahoo-mail-sln15241.html"
            : fastmail ? "https://www.fastmail.help/hc/en-us/articles/360058752854-App-passwords" : ""
        function clearCredentials() { loginField.text = ""; passwordField.text = ""; }
        function defaultKind() {
            const kinds = root.providerKinds(providerPicker.currentProvider, false);
            return kinds.length > 0 ? kinds[0] : "";
        }
        function syncKind() {
            const kinds = root.providerKinds(providerPicker.currentProvider, false);
            if (kinds.indexOf(selectedKind) < 0) selectedKind = kinds.length > 0 ? kinds[0] : "";
        }
        function focusReview() {
            Qt.callLater(() => {
                if (!addDialog || !addDialog.opened) return;
                addScroll.contentItem.contentY = 0;
                if (!addDialog.reviewing) providerPicker.forceActiveFocus();
                else if (addDialog.caldav) {
                    if (addDialog.customServer && !serverField.readOnly) serverField.forceActiveFocus();
                    else loginField.forceActiveFocus();
                } else if (!addDialog.browserProvider) serverField.forceActiveFocus();
                else if (continueButton.enabled) continueButton.forceActiveFocus();
                else addCancel.forceActiveFocus();
            });
        }
        onAboutToHide: clearCredentials()
        onReviewingChanged: if (opened) focusReview()
        onCaldavChanged: if (opened) clearCredentials()
        function revealFocused(item) {
            Qt.callLater(() => {
                if (!addDialog || !item || !addDialog.opened || !item.activeFocus) return;
                const flick = addScroll.contentItem;
                const viewportY = item.mapToItem(flick, 0, 0).y;
                if (viewportY < 8)
                    flick.contentY = Math.max(0, flick.contentY + viewportY - 8);
                else if (viewportY + item.height > flick.height - 8)
                    flick.contentY = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height),
                        flick.contentY + viewportY + item.height - flick.height + 8));
            });
        }
        title: calendarAccountId.length > 0 ? qsTr("Connect Fastmail calendars")
            : reconnectId.length > 0 ? qsTr("Reconnect %1").arg(providerPicker.currentText) : qsTr("Add account")
        onOpened: focusReview()
        contentItem: SettingsScrollView {
            id: addScroll
            objectName: "onlineAccountsAddScroll"
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: addScroll.availableWidth
                spacing: 14
                Label {
                    Layout.fillWidth: true
                    text: qsTr("1 · Choose your provider")
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    visible: !addDialog.reviewing
                }
                AccountProviderPicker {
                    id: providerPicker
                    objectName: "onlineAccountsProvider"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    googleAvailable: root.googleAvailable
                    microsoftAvailable: root.microsoftAvailable
                    fastmailAvailable: root.fastmailAvailable
                    dropboxAvailable: root.dropboxAvailable
                    protonMailAvailable: root.protonMailAvailable
                    protonDriveAvailable: root.protonDriveAvailable
                    caldavAvailable: root.caldavAvailable
                    standardsAvailable: root.standardsAvailable
                    experimentalServicesAvailable: root.experimentalServicesAvailable
                    icloudDriveAvailable: root.icloudDriveAvailable
                    visible: !addDialog.reviewing
                    enabled: !addDialog.reviewing
                    onCurrentProviderChanged: addDialog.syncKind()
                    onFocused: item => addDialog.revealFocused(item)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: !addDialog.reviewing
                        && root.providerKinds(providerPicker.currentProvider, false).length > 1
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("What would you like to connect?")
                        color: ShellTheme.onSurface
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Repeater {
                            model: root.providerKinds(providerPicker.currentProvider, false)
                            delegate: ShellButton {
                                required property string modelData
                                objectName: "onlineAccountsKind-" + modelData
                                text: root.kindName(modelData)
                                checkable: true
                                checked: addDialog.selectedKind === modelData
                                implicitHeight: 44
                                onClicked: addDialog.selectedKind = modelData
                                onActiveFocusChanged: if (activeFocus) addDialog.revealFocused(this)
                                Accessible.role: Accessible.RadioButton
                            }
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: !addDialog.reviewing
                    text: addDialog.selectedKind === "email"
                        ? addDialog.proton
                            ? qsTr("Proton Mail links the official Bridge's local encrypted endpoints. Bridge continues to own the Proton cloud session.")
                            : qsTr("Email checks encrypted IMAP and SMTP authentication only. It does not read messages or send mail.")
                        : addDialog.selectedKind === "files"
                        ? addDialog.proton
                            ? qsTr("Proton Drive links the official CLI's existing current-user session. It does not list or transfer files.")
                            : addDialog.dropbox
                            ? qsTr("Dropbox Files sign-in validates your account and root metadata only. It does not list, transfer, synchronize or index files.")
                            : qsTr("Files checks one HTTPS WebDAV collection root only. It does not list or transfer files.")
                        : qsTr("Choose a provider to review its sign-in method and access. No connection is made until you continue on the next step.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: addDialog.reviewing
                    spacing: 14
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    AccountProviderIcon {
                        provider: providerPicker.currentProvider
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            text: addDialog.reconnectId.length > 0 ? qsTr("Connect securely") : qsTr("2 · Review and connect")
                            font.weight: Font.DemiBold
                            color: ShellTheme.onSurface
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: addDialog.caldav ? qsTr("Connect %1 calendars with an app password.").arg(providerPicker.currentText)
                                : qsTr("Continue with %1 in your browser.").arg(providerPicker.currentText)
                            color: ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: addDialog.fastmail && addDialog.reconnectId.length === 0 && addDialog.calendarAccountId.length === 0
                    spacing: 4
                    ShellRadioButton {
                        objectName: "onlineAccountsFastmailCalendarMode"
                        text: qsTr("Calendar connection")
                        implicitHeight: 44
                        checked: addDialog.selectedKind === "calendar"
                        onClicked: addDialog.selectedKind = "calendar"
                        onActiveFocusChanged: if (activeFocus) addDialog.revealFocused(this)
                    }
                    ShellRadioButton {
                        objectName: "onlineAccountsFastmailAccountMode"
                        text: qsTr("Account sign-in only")
                        implicitHeight: 44
                        checked: addDialog.selectedKind === "account"
                        onClicked: addDialog.selectedKind = "account"
                        onActiveFocusChanged: if (activeFocus) addDialog.revealFocused(this)
                    }
                }
                Label {
                    objectName: "onlineAccountsGoogleUnavailable"
                    Layout.fillWidth: true
                    visible: addDialog.google && !root.googleAvailable
                    text: qsTr("Google sign-in is unavailable in this build. A HyprShelld Google Desktop app registration must be configured by the packager. Nextcloud remains available.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }
                Label {
                    objectName: "onlineAccountsMicrosoftUnavailable"
                    Layout.fillWidth: true
                    visible: addDialog.microsoft && !root.microsoftAvailable
                    text: qsTr("Microsoft sign-in is unavailable in this build. A HyprShelld Microsoft native app registration for personal and work or school accounts must be configured by the packager. Nextcloud remains available.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }
                Label {
                    objectName: "onlineAccountsFastmailUnavailable"
                    Layout.fillWidth: true
                    visible: addDialog.fastmail && !addDialog.caldav && !root.fastmailAvailable
                    text: qsTr("Fastmail sign-in is unavailable in this build. A HyprShelld Fastmail native app registration must be configured by the packager. Nextcloud remains available.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }
                Label {
                    objectName: "onlineAccountsDropboxUnavailable"
                    Layout.fillWidth: true
                    visible: addDialog.dropbox && !root.dropboxAvailable
                    text: qsTr("Dropbox Files sign-in is unavailable in this build. A HyprShelld Dropbox native app registration must be configured by the packager. Other providers remain available.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }
                Label {
                    objectName: "onlineAccountsCalDavUnavailable"
                    Layout.fillWidth: true
                    visible: addDialog.caldav && !root.caldavAvailable
                    text: qsTr("Calendar connections are unavailable from the current account service. Reload accounts or use a build with CalDAV support.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: (!addDialog.caldav && !addDialog.browserProvider) || addDialog.customServer
                    text: addDialog.customServer ? qsTr("CalDAV server address") : qsTr("Nextcloud server address")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                ShellTextField {
                    id: serverField
                    objectName: "onlineAccountsServerInput"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: (!addDialog.caldav && !addDialog.browserProvider) || addDialog.customServer
                    implicitHeight: 44
                    placeholderText: "https://cloud.example.com"
                    maximumLength: 2048
                    readOnly: addDialog.reconnectId.length > 0
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                    Accessible.name: addDialog.customServer ? qsTr("CalDAV HTTPS server address") : qsTr("Nextcloud HTTPS server address")
                    onActiveFocusChanged: if (activeFocus) addDialog.revealFocused(this)
                    onAccepted: continueButton.clicked()
                }
                Label {
                    Layout.fillWidth: true
                    visible: (!addDialog.caldav && !addDialog.browserProvider) || addDialog.customServer
                    text: addDialog.customServer ? qsTr("Use the HTTPS CalDAV address supplied by your provider. Only a verified calendar collection is retained.")
                        : qsTr("Use the server's HTTPS base address, including its subfolder if applicable. Your password and two-factor code stay in the provider's browser sign-in.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: addDialog.caldav
                    text: qsTr("Use an app-specific password, not your main account password.")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                ShellButton {
                    objectName: "onlineAccountsAppPasswordHelpLink"
                    property string helpUrl: addDialog.appPasswordHelpUrl
                    Layout.fillWidth: true
                    visible: addDialog.caldav && helpUrl.length > 0
                    text: qsTr("How to create an app password ↗")
                    implicitHeight: Math.max(44, helpText.implicitHeight + 16)
                    flat: true
                    contentItem: Label {
                        id: helpText
                        text: parent.text
                        color: ShellTheme.primary
                        wrapMode: Text.Wrap
                    }
                    onActiveFocusChanged: if (activeFocus) addDialog.revealFocused(this)
                    onClicked: if (helpUrl.length > 0) Qt.openUrlExternally(helpUrl)
                }
                Label {
                    Layout.fillWidth: true
                    visible: addDialog.caldav
                    text: qsTr("Account username or email")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                ShellTextField {
                    id: loginField
                    objectName: "onlineAccountsCalDavLogin"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: addDialog.caldav
                    implicitHeight: 44
                    maximumLength: 512
                    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: qsTr("Calendar account username or email")
                    onActiveFocusChanged: if (activeFocus) addDialog.revealFocused(this)
                    onAccepted: passwordField.forceActiveFocus()
                }
                Label {
                    Layout.fillWidth: true
                    visible: addDialog.caldav
                    text: qsTr("App password")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                ShellTextField {
                    id: passwordField
                    objectName: "onlineAccountsCalDavPassword"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: addDialog.caldav
                    implicitHeight: 44
                    maximumLength: 4096
                    echoMode: TextInput.Password
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: qsTr("Calendar app password")
                    onActiveFocusChanged: if (activeFocus) addDialog.revealFocused(this)
                    onAccepted: continueButton.clicked()
                }
                Label {
                    objectName: "onlineAccountsAppPasswordHelp"
                    Layout.fillWidth: true
                    visible: addDialog.caldav
                    text: qsTr("Create an app-specific password in your provider's security settings. Do not enter your main account password, passkey or two-factor code. Your provider may require two-factor authentication and a plan that supports CalDAV.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    objectName: "onlineAccountsAccessDisclosure"
                    Layout.fillWidth: true
                    text: addDialog.caldav
                        ? qsTr("Your provider's app password may authorize broader account access, including services beyond calendars. HyprShelld uses it only to check the calendar principal and discover calendar collections over HTTPS, then retains it in your system keyring. This does not synchronize or display events, send messages, or access files. A discovered collection is not proof of a verified email address.")
                        : addDialog.fastmail
                        ? qsTr("Fastmail sign-in requests only its core session permission (urn:ietf:params:jmap:core), not mail, calendar or file permissions. HyprShelld verifies the session and its single personal account ID; this is not OIDC sign-in or proof of a verified email address. Fastmail handles passwords and two-factor authentication in your browser. Retained authorization is saved in your system keyring. Interrupted or unconfirmed renewal requires Reconnect.")
                        : addDialog.google
                        ? qsTr("Google sign-in requests only your account identity and email address (openid and email), with retained authorization so you can check the account later. It does not request Calendar, Gmail or Drive permissions. Google handles passwords, passkeys and two-factor authentication in your browser. The verified connection is saved in your system keyring, which may ask to unlock.")
                        : addDialog.microsoft
                        ? qsTr("Connect a personal Microsoft account or a work or school account. Sign-in requests only identity and account labels (openid, profile and email), with offline_access to retain authorization. It does not request Calendar, Mail or Drive permissions. Microsoft handles passwords, passkeys and two-factor authentication in your browser; organization policies may prevent sign-in. The verified connection is saved in your system keyring, which may ask to unlock.")
                        : addDialog.dropbox
                        ? qsTr("Dropbox sign-in requests account identity plus Files metadata, content read and content write access. HyprShelld validates the account and obtains a metadata cursor without listing or transferring files. No mount, synchronization, file browser or Searchd indexing is enabled. Retained authorization is saved in your system keyring.")
                        : qsTr("Nextcloud issues an app password that may allow broader access to your account. Sign-in verifies your identity and does not fetch calendars, messages, files or notes. The credential is saved in your system keyring, which may ask to unlock.")
                            + (addDialog.reconnectId.length > 0 && root.notesAccess.enabled
                                ? "\n\n" + qsTr("Reconnecting turns off Notes access.") + " " + root.notesRetention : "")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: !addDialog.caldav
                    text: qsTr("Passwords, passkeys and two-factor codes stay with your provider. HyprShelld saves retained authorization in your system keyring, which may ask to unlock.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                }
            }
        }
        footer: Item {
            implicitHeight: 68
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            RowLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
            ShellButton {
                id: addCancel
                objectName: "onlineAccountsAddCancel"
                text: qsTr("Cancel")
                implicitHeight: 44
                onClicked: addDialog.reject()
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                objectName: "onlineAccountsAddBack"
                text: qsTr("Back")
                implicitHeight: 44
                visible: addDialog.reviewing && addDialog.reconnectId.length === 0 && addDialog.calendarAccountId.length === 0
                onClicked: { addDialog.clearCredentials(); addDialog.reviewing = false; }
            }
            ShellButton {
                objectName: "onlineAccountsReview"
                text: addDialog.selectedKind === "email" ? qsTr("Set up email")
                    : addDialog.selectedKind === "files" ? qsTr("Set up files") : qsTr("Review access")
                implicitHeight: 44
                visible: !addDialog.reviewing
                enabled: root.controlsEnabled && addDialog.selectedKind.length > 0
                highlighted: true
                onClicked: {
                    if (!enabled) return;
                    if (addDialog.selectedKind === "email") {
                        addDialog.close();
                        if (addDialog.proton) protonDialog.openFor("email", "");
                        else root.openEmail(null);
                    } else if (addDialog.selectedKind === "files") {
                        if (addDialog.proton) {
                            addDialog.close();
                            protonDialog.openFor("files", "");
                        } else if (addDialog.dropbox) addDialog.reviewing = true;
                        else {
                            addDialog.close();
                            root.openFiles(null);
                        }
                    } else addDialog.reviewing = true;
                }
            }
            ShellButton {
                id: continueButton
                objectName: "onlineAccountsContinue"
                text: addDialog.caldav ? qsTr("Connect") : qsTr("Continue")
                implicitHeight: 44
                visible: addDialog.reviewing
                highlighted: true
                enabled: addDialog.reviewing && root.controlsEnabled && (addDialog.caldav
                    ? root.caldavAvailable && loginField.text.trim().length > 0 && passwordField.text.length > 0
                        && (!addDialog.customServer || serverField.text.trim().length > 0)
                    : addDialog.fastmail ? root.fastmailAvailable : addDialog.microsoft ? root.microsoftAvailable
                    : addDialog.google ? root.googleAvailable : addDialog.dropbox ? root.dropboxAvailable
                    : serverField.text.trim().length > 0)
                onClicked: {
                    if (!enabled || !addDialog.opened) return;
                    const server = serverField.text.trim();
                    const account = addDialog.reconnectId;
                    const google = addDialog.google;
                    const microsoft = addDialog.microsoft;
                    const fastmail = addDialog.fastmail;
                    const dropbox = addDialog.dropbox;
                    const caldav = addDialog.caldav;
                    const calendarAccount = addDialog.calendarAccountId;
                    const provider = providerPicker.currentProvider;
                    const calendarProvider = provider === "custom" ? "caldav" : provider;
                    const login = loginField.text.trim();
                    const password = passwordField.text;
                    const calendarServer = addDialog.customServer ? server : "";
                    addDialog.clearCredentials();
                    addDialog.close();
                    if (calendarAccount.length > 0) root.calendarsConnectRequested(calendarAccount, login, password);
                    else if (caldav) root.caldavAddRequested(calendarProvider, calendarServer, login, password, account);
                    else if (dropbox) root.dropboxAddRequested(account);
                    else if (fastmail) root.fastmailAddRequested(account);
                    else if (microsoft) root.microsoftAddRequested(account);
                    else if (google) root.googleAddRequested(account);
                    else root.addRequested(server, account);
                }
            }
            }
        }
    }

    AccountMailDialog {
        id: mailDialog
        controlsEnabled: root.controlsEnabled && root.standardsAvailable
        mirrorLayout: root.LayoutMirroring.enabled
        onConnectRequested: (accountId, provider, incomingHost, incomingPort, incomingSecurity,
            incomingLogin, incomingPassword, outgoingHost, outgoingPort, outgoingSecurity,
            outgoingLogin, outgoingPassword) => root.mailConnectRequested(accountId, provider,
                incomingHost, incomingPort, incomingSecurity, incomingLogin, incomingPassword,
                outgoingHost, outgoingPort, outgoingSecurity, outgoingLogin, outgoingPassword)
    }

    AccountProtonDialog {
        id: protonDialog
        controlsEnabled: root.controlsEnabled && root.companionServicesAvailable
        mailAvailable: root.protonMailAvailable
        driveAvailable: root.protonDriveAvailable
        mirrorLayout: root.LayoutMirroring.enabled
        onMailConnectRequested: (reconnectAccountId, mailboxIdentity, bridgePassword,
            imapPort, imapSecurity, smtpPort, smtpSecurity, certificateSha256) =>
            root.protonMailConnectRequested(reconnectAccountId, mailboxIdentity, bridgePassword,
                imapPort, imapSecurity, smtpPort, smtpSecurity, certificateSha256)
        onDriveConnectRequested: reconnectAccountId => root.protonDriveConnectRequested(reconnectAccountId)
    }

    AccountICloudDriveDialog {
        id: icloudDriveDialog
        property string accountId: ""
        available: root.icloudDriveAvailable && root.experimentalServicesAvailable
        busy: root.busy && root.icloudDriveChallenge.length === 0
            && (root.operation === "connect-icloud-files"
                || root.operation === "reconnect-icloud-files")
        challengeKind: root.icloudDriveChallenge.length > 0 ? root.icloudDriveChallenge : "none"
        challengeHint: root.icloudDriveChallengeHint
        mirrorLayout: root.LayoutMirroring.enabled
        onConnectRequested: (appleAccount, primaryPassword, retainPrimaryPassword) =>
            root.icloudDriveConnectRequested(accountId, appleAccount, primaryPassword,
                retainPrimaryPassword)
        onChallengeSubmitted: response => root.icloudDriveChallengeSubmitted(response)
        onCancelRequested: {
            if (root.busy && (root.operation === "connect-icloud-files"
                    || root.operation === "reconnect-icloud-files")) root.cancelRequested();
            else root.icloudDrivePromptResetRequested();
        }
        onRetryRequested: root.icloudDrivePromptResetRequested()
        onClosed: accountId = ""
    }

    AccountFilesDialog {
        id: filesDialog
        controlsEnabled: root.controlsEnabled && root.standardsAvailable
        mirrorLayout: root.LayoutMirroring.enabled
        onConnectRequested: (accountId, provider, server, loginName, appPassword) =>
            root.filesConnectRequested(accountId, provider, server, loginName, appPassword)
    }

    SettingsDialog {
        id: serviceAuthorizationDialog
        objectName: "onlineAccountsServiceAuthorizationDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(540, Math.max(280, parent ? parent.width - 32 : 540))
        height: Math.min(520, Math.max(300, parent ? parent.height - 32 : 520))
        modal: true
        font.family: ShellTheme.fontFamily
        closePolicy: Popup.CloseOnEscape
        property string accountId: ""
        property string kind: ""
        readonly property var account: root.accountForId(accountId)
        title: qsTr("Connect %1").arg(root.kindName(kind))
        onOpened: Qt.callLater(() => { if (opened) serviceAuthorizationCancel.forceActiveFocus(); })
        contentItem: SettingsScrollView {
            id: serviceAuthorizationScroll
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: serviceAuthorizationScroll.availableWidth
                spacing: 14
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    AccountProviderIcon {
                        provider: serviceAuthorizationDialog.account ? serviceAuthorizationDialog.account.provider : ""
                        Layout.preferredWidth: 44
                        Layout.preferredHeight: 44
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            text: serviceAuthorizationDialog.account
                                ? qsTr("%1 · %2").arg(root.providerName(serviceAuthorizationDialog.account.provider))
                                    .arg(serviceAuthorizationDialog.account.displayName || qsTr("Saved account")) : ""
                            textFormat: Text.PlainText
                            color: ShellTheme.onSurface
                            font.weight: Font.DemiBold
                            wrapMode: Text.WrapAnywhere
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("One service, independently authorized")
                            color: ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                        }
                    }
                }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: ShellTheme.outline }
                Label {
                    objectName: "onlineAccountsServiceAuthorizationAccess"
                    Layout.fillWidth: true
                    text: serviceAuthorizationDialog.kind === "calendar"
                        ? qsTr("HyprShelld will request permission to read and manage calendars for this account.")
                        : serviceAuthorizationDialog.kind === "email"
                        ? serviceAuthorizationDialog.account && serviceAuthorizationDialog.account.provider === "microsoft"
                            ? qsTr("HyprShelld will request permission to read and manage mail, send messages and read your Microsoft profile to verify your sending address.")
                            : qsTr("HyprShelld will request permission to read and manage mail and to send messages for this account.")
                        : qsTr("HyprShelld will request permission to read and manage files for this account.")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("This authorization is separate from the other service cards. Connecting or reconnecting it does not broaden Calendar, Email or Files access that you did not select.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: serviceAuthorizationDialog.kind === "calendar"
                        ? qsTr("The connection check reads bounded calendar metadata only. It does not download events or enable synchronization.")
                        : serviceAuthorizationDialog.kind === "email"
                        ? qsTr("The connection check reads bounded account or mailbox metadata only. It does not download messages or send a test message.")
                        : qsTr("The connection check reads bounded root metadata only. It does not list, transfer, mount, synchronize or index files.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Continue with the same provider identity shown above. A different browser account is rejected and the current saved connection is retained. Your provider handles passwords, passkeys and two-factor authentication.")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
            }
        }
        footer: SettingsDialog.Actions {
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            ShellButton {
                id: serviceAuthorizationCancel
                objectName: "onlineAccountsServiceAuthorizationCancel"
                text: qsTr("Cancel")
                implicitHeight: 44
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: serviceAuthorizationDialog.reject()
            }
            ShellButton {
                objectName: "onlineAccountsServiceAuthorizationContinue"
                text: qsTr("Continue in browser")
                implicitHeight: 44
                enabled: root.controlsEnabled && serviceAuthorizationDialog.account !== null
                    && root.browserService(serviceAuthorizationDialog.account, serviceAuthorizationDialog.kind)
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    if (!enabled || !serviceAuthorizationDialog.opened) return;
                    const id = serviceAuthorizationDialog.accountId;
                    const kind = serviceAuthorizationDialog.kind;
                    const dropbox = serviceAuthorizationDialog.account.provider === "dropbox";
                    serviceAuthorizationDialog.close();
                    if (dropbox) root.dropboxAddRequested(id);
                    else root.serviceAuthorizationRequested(id, kind);
                }
            }
        }
    }

    SettingsDialog {
        id: disconnectDialog
        objectName: "onlineAccountsServiceDisconnectDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(500, Math.max(280, parent ? parent.width - 32 : 500))
        height: Math.min(360, Math.max(260, parent ? parent.height - 32 : 360))
        modal: true
        font.family: ShellTheme.fontFamily
        closePolicy: Popup.CloseOnEscape
        property string accountId: ""
        property string kind: ""
        readonly property var account: root.accountForId(accountId)
        title: kind === "calendar" ? qsTr("Disconnect Calendar?")
            : kind === "email" ? qsTr("Disconnect Email?") : qsTr("Disconnect Files?")
        onOpened: Qt.callLater(() => { if (opened) disconnectCancel.forceActiveFocus(); })
        contentItem: SettingsScrollView {
            id: disconnectScroll
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Label {
                width: disconnectScroll.availableWidth
                text: disconnectDialog.account && disconnectDialog.account.provider === "proton"
                    ? disconnectDialog.kind === "email"
                        ? qsTr("This unlinks HyprShelld from the local Bridge endpoints and deletes its retained Bridge-generated password and certificate pin. It does not log out, stop, disable, or alter Proton Mail Bridge, and it does not delete messages.")
                        : qsTr("This removes only HyprShelld's reference to the current Proton Drive CLI session. It does not run CLI logout, clear its cache, delete its keyring entry, list or change remote files, or affect Proton Mail Bridge.")
                    : disconnectDialog.account && disconnectDialog.account.provider === "icloud"
                        && disconnectDialog.kind === "files"
                    ? qsTr("This forgets only HyprShelld's local experimental iCloud Drive session and its dedicated keyring credential. It does not revoke Apple-side trust, sign out another application, list or change remote files, or affect this account's independent Calendar and Email connections. Review your Apple Account security settings if you also want to revoke provider-side access.")
                    : disconnectDialog.kind === "calendar"
                    ? qsTr("This removes only the saved Calendar authorization and its dedicated keyring credential. It does not delete provider events or remove independent Email or Files access. HyprShelld has not enabled event synchronization for this provider connection. Provider-side authorization may still need to be revoked in your provider's security settings.")
                    : disconnectDialog.kind === "email"
                    ? qsTr("This removes only the saved Email connection and its dedicated keyring credential. It does not delete provider messages, change your mailbox, or remove independent Calendar or Files connections. If Email is the account's only service, the empty local account entry is also removed.")
                        + (disconnectDialog.accountId === root.selectedAccountId && root.fastmailNotes && root.notesAccess.enabled
                            ? "\n\n" + qsTr("Disconnecting Email turns off Notes access.") + " " + root.notesRetention : "")
                    : qsTr("This removes only the saved Files connection and its dedicated keyring credential. It does not delete provider files, unmount a filesystem, erase a local cache, or remove independent Calendar or Email connections. If Files is the account's only service, the empty local account entry is also removed.")
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
            }
        }
        footer: SettingsDialog.Actions {
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            ShellButton {
                id: disconnectCancel
                objectName: "onlineAccountsServiceDisconnectCancel"
                text: qsTr("Cancel")
                implicitHeight: 44
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: disconnectDialog.reject()
            }
            ShellButton {
                objectName: "onlineAccountsServiceDisconnectConfirm"
                text: qsTr("Disconnect")
                implicitHeight: 44
                enabled: root.controlsEnabled && root.accountForId(disconnectDialog.accountId) !== null
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    if (!enabled || !disconnectDialog.opened) return;
                    const id = disconnectDialog.accountId;
                    const kind = disconnectDialog.kind;
                    disconnectDialog.close();
                    if (kind === "calendar") root.calendarsDisconnectRequested(id);
                    else if (kind === "email") root.emailDisconnectRequested(id);
                    else if (kind === "files") root.filesDisconnectRequested(id);
                }
            }
        }
    }

    SettingsDialog {
        id: removeDialog
        objectName: "onlineAccountsRemoveDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(500, Math.max(280, parent ? parent.width - 32 : 500))
        height: Math.min(380, Math.max(280, parent ? parent.height - 32 : 380))
        modal: true
        font.family: ShellTheme.fontFamily
        closePolicy: Popup.CloseOnEscape
        property string accountId: ""
        title: qsTr("Remove local connection?")
        onOpened: Qt.callLater(() => { if (removeDialog.opened) removeCancel.forceActiveFocus(); })
        contentItem: SettingsScrollView {
            id: removeScroll
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Label {
                width: removeScroll.availableWidth
                text: root.accountForId(removeDialog.accountId)
                        && root.accountForId(removeDialog.accountId).provider === "proton"
                    ? (root.officialCompanion(root.accountForId(removeDialog.accountId).files)
                        ? qsTr("This removes only HyprShelld's local reference. The Proton Drive CLI stays signed in; its keyring entry, cache and data remain untouched. No remote files are listed, changed or deleted.")
                        : qsTr("This removes HyprShelld's local Bridge connection and retained Bridge-generated password. Proton Mail Bridge stays signed in and running; its cloud session, keyring, cache and messages remain untouched."))
                    : qsTr("This removes the account and its retained credential from this computer. Your provider account, remote data and browser session are unchanged. Provider-side access is not revoked. If the keyring cannot delete the credential, removal stays pending until you retry.")
                    + (removeDialog.accountId === root.selectedAccountId && root.notesIdentity && root.notesAccess.enabled
                        ? "\n\n" + qsTr("Removing the account turns off Notes access.") + " " + root.notesRetention : "")
                    + (root.accountForId(removeDialog.accountId) && root.accountForId(removeDialog.accountId).calendar
                        && !root.providerApi(root.accountForId(removeDialog.accountId).calendar)
                        ? "\n\n" + qsTr("Calendar sharing must pause before removal finishes. Downloaded events and offline changes remain on this computer and can still be accessed by compatible calendar apps. Removal does not erase this cache or undo a request already sent to the provider.") : "")
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
            }
        }
        footer: SettingsDialog.Actions {
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            ShellButton {
                id: removeCancel
                objectName: "onlineAccountsRemoveCancel"
                text: qsTr("Cancel")
                implicitHeight: 44
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: removeDialog.reject()
            }
            ShellButton {
                objectName: "onlineAccountsRemoveConfirm"
                text: qsTr("Remove")
                implicitHeight: 44
                enabled: root.controlsEnabled && root.accountForId(removeDialog.accountId) !== null
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    if (!enabled || !removeDialog.opened) return;
                    const id = removeDialog.accountId;
                    removeDialog.close();
                    root.removeRequested(id);
                }
            }
        }
    }

    SettingsDialog {
        id: notesDialog
        objectName: "onlineAccountsNotesDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(520, Math.max(280, parent ? parent.width - 32 : 520))
        height: Math.min(360, Math.max(280, parent ? parent.height - 32 : 360))
        modal: true
        font.family: ShellTheme.fontFamily
        closePolicy: Popup.CloseOnEscape
        property string accountId: ""
        property string revision: ""
        property string identity: ""
        property bool enableSync: false
        readonly property string currentIdentity: root.fastmailNotes
            ? root.selectedAccount.email.incoming.loginName + "\n" + root.selectedAccount.email.incoming.host
            : root.selectedAccount
            ? root.selectedAccount.identity + "\n" + root.selectedAccount.server : ""
        readonly property bool current: root.visible && root.canChangeNotes
            && accountId === root.selectedAccountId && revision === root.notesAccess.revision
            && identity === currentIdentity && enableSync !== root.notesAccess.enabled
        onCurrentChanged: if (!current && visible) close()
        title: enableSync ? qsTr("Turn on Notes?") : qsTr("Turn off Notes?")
        onOpened: {
            notesScroll.contentItem.contentY = 0;
            notesCancel.forceActiveFocus();
        }
        contentItem: SettingsScrollView {
            id: notesScroll
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Label {
                objectName: "onlineAccountsNotesDisclosure"
                width: notesScroll.availableWidth
                text: notesDialog.identity + "\n\n"
                    + (root.fastmailNotes
                        ? notesDialog.enableSync
                            ? qsTr("Online Accounts uses your saved Fastmail mail app password. This password can access your entire mailbox. Notepadd only uses the Notes folder. Emaild stays under your separate control.\n\nNotes download automatically for offline use. Drafts stay local until you publish a new text note or copy. Existing notes on Fastmail stay unchanged.")
                            : root.notesRetention + "\n\n" + qsTr("Email access stays unchanged. A publication already sent may still finish.")
                        : notesDialog.enableSync
                        ? qsTr("Notepadd downloads copies for offline use and can create, edit and delete notes on Nextcloud. Changes sync both ways. Scratch Pad and local notes stay on this computer.\n\nOnline Accounts uses your saved Nextcloud app password, which may allow broader access. This choice leaves Files and other services unchanged.")
                        : root.notesRetention + "\n\n" + qsTr("Turning off access leaves notes on Nextcloud. Changes already sent may still take effect."))
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
        }
        footer: SettingsDialog.Actions {
            id: notesActions
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            ShellButton {
                id: notesCancel
                objectName: "onlineAccountsNotesCancel"
                text: qsTr("Cancel")
                width: (notesActions.availableWidth - notesActions.spacing) / 2
                implicitHeight: 44
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: notesDialog.reject()
            }
            ShellButton {
                objectName: "onlineAccountsNotesConfirm"
                text: notesDialog.enableSync ? qsTr("Turn on Notes") : qsTr("Turn off Notes")
                width: (notesActions.availableWidth - notesActions.spacing) / 2
                implicitHeight: 44
                enabled: notesDialog.current
                font.weight: Font.DemiBold
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    if (!enabled || !notesDialog.opened) return;
                    notesDialog.close();
                    root.notesAccessRequested(notesDialog.accountId, notesDialog.revision, notesDialog.enableSync);
                }
            }
        }
    }

    SettingsDialog {
        id: sharingDialog
        objectName: "onlineAccountsSharingDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(520, Math.max(280, parent ? parent.width - 32 : 520))
        height: Math.min(450, Math.max(280, parent ? parent.height - 32 : 450))
        padding: 20
        modal: true
        font.family: ShellTheme.fontFamily
        closePolicy: Popup.CloseOnEscape
        property string accountId: ""
        property bool enableSharing: true
        property string accountSnapshot: ""
        title: enableSharing ? qsTr("Share calendar events?") : qsTr("Pause calendar sharing?")
        onOpened: Qt.callLater(() => { if (sharingDialog.opened) sharingCancel.forceActiveFocus(); })
        contentItem: SettingsScrollView {
            id: sharingScroll
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Label {
                objectName: "onlineAccountsSharingDisclosure"
                width: sharingScroll.availableWidth
                text: sharingDialog.enableSharing
                    ? qsTr("Calendar sharing downloads personal event data and allows compatible apps running as your user, including Calendard and GNOME Calendar, to access those calendars through Evolution Data Server. Writable calendars can receive changes from these apps.\n\nYour password stays in the system keyring, but downloaded event caches are not encrypted by that keyring. Pausing sharing or removing the account retains downloaded events and offline changes. Enabling sharing can upload previously saved offline changes.\n\nDisabling Calendard only disables the app; it does not pause this sharing.")
                    : qsTr("Pause stops synchronization after the calendar service confirms that earlier work has finished. Until that confirmation arrives, the pause is unconfirmed. A request already sent may have changed data at the provider.\n\nDownloaded events and offline changes stay on this computer, accessible to compatible calendar apps. Calendars with previously confirmed write access can still accept offline edits. Those changes can upload when sharing resumes. Pause is not erasure or a read-only archive.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
        }
        footer: SettingsDialog.Actions {
            LayoutMirroring.enabled: root.LayoutMirroring.enabled
            LayoutMirroring.childrenInherit: true
            ShellButton {
                id: sharingCancel
                objectName: "onlineAccountsSharingCancel"
                text: qsTr("Cancel")
                implicitHeight: 44
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: sharingDialog.reject()
            }
            ShellButton {
                objectName: "onlineAccountsSharingConfirm"
                text: sharingDialog.enableSharing ? qsTr("Enable sharing") : qsTr("Pause sharing")
                implicitHeight: 44
                enabled: root.sharingAllowed(sharingDialog.accountId)
                    && root.sharingIdentity(sharingDialog.accountId) === sharingDialog.accountSnapshot
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    if (!enabled || !sharingDialog.opened) return;
                    const id = sharingDialog.accountId;
                    const share = sharingDialog.enableSharing;
                    sharingDialog.close();
                    root.calendarSharingRequested(id, share);
                }
            }
        }
    }
}
