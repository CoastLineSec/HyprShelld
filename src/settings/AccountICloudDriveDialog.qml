pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellDialog {
    id: root
    objectName: "onlineAccountsICloudDriveDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(610, Math.max(300, parent ? parent.width - 32 : 610))
    height: Math.min(700, Math.max(360, parent ? parent.height - 32 : 700))
    padding: 20
    modal: true
    closePolicy: Popup.CloseOnEscape
    font.family: ShellTheme.fontFamily
    title: qsTr("Experimental iCloud Drive connection")

    property bool available: false
    property bool busy: false
    property string challengeKind: "none"
    property string challengeHint: ""
    property bool mirrorLayout: false
    property bool savedPasswordAvailable: false

    readonly property bool challengeRecognized: ["none", "two-factor", "sms", "adp",
        "terms", "security-key", "rate-limited"].indexOf(challengeKind) >= 0
    readonly property string effectiveChallengeKind: challengeRecognized ? challengeKind : "security-key"
    readonly property bool initialMode: effectiveChallengeKind === "none"
    readonly property bool codeMode: effectiveChallengeKind === "two-factor"
        || effectiveChallengeKind === "sms"
    readonly property bool smsFallbackAvailable: effectiveChallengeKind === "two-factor"
        && challengeHint === "sms-available"
    readonly property bool retryMode: effectiveChallengeKind === "adp"
        || effectiveChallengeKind === "terms"
    readonly property bool initialInputValid: appleEmailValid(appleIdField.text)
        && (primaryPasswordField.text.length > 0 || savedPasswordAvailable)
    readonly property bool challengeInputValid: /^[0-9]{6}$/.test(challengeField.text)

    signal connectRequested(string appleId, string primaryPassword, bool retainPassword)
    signal challengeSubmitted(string value)
    signal cancelRequested()
    signal retryRequested()

    function appleEmailValid(value) {
        const email = String(value || "").trim();
        const at = email.indexOf("@");
        return email.length > 0 && email.length <= 254
            && at > 0 && at === email.lastIndexOf("@") && at < email.length - 1
            && !/[:\[\]=\r\n]/.test(email);
    }

    function openFor(appleId, hasSavedPassword) {
        clearAllInputs();
        savedPasswordAvailable = hasSavedPassword === true;
        appleIdField.text = appleId || "";
        retainPassword.checked = savedPasswordAvailable;
        open();
    }

    function clearSensitiveInputs() {
        primaryPasswordField.text = "";
        retainPassword.checked = false;
        challengeField.text = "";
    }

    function clearAllInputs() {
        appleIdField.text = "";
        clearSensitiveInputs();
        savedPasswordAvailable = false;
    }

    function challengeDescription() {
        switch (effectiveChallengeKind) {
        case "two-factor":
            return qsTr("Enter the verification code shown on a trusted Apple device. HyprShelld uses it only for this connection attempt.");
        case "sms":
            return qsTr("Enter the verification code Apple sent to the selected trusted phone number. HyprShelld uses it only for this connection attempt.");
        case "adp":
            return qsTr("Advanced Data Protection can remain enabled. Turn on Access iCloud Data on the Web in Apple’s settings and approve any trusted-device prompt, then return and retry. HyprShelld cannot change this setting or disable Advanced Data Protection.");
        case "terms":
            return qsTr("Apple requires you to review updated terms. Open Apple’s site, complete them yourself, then return and retry.");
        case "rate-limited":
            return qsTr("Apple temporarily limited sign-in attempts. Stop retrying and try again later. Your iCloud Calendar and Email connections remain connected.");
        default:
            return qsTr("This Apple Account uses a security-key flow this version has not qualified. No new or replacement iCloud Drive connection was saved; any previous connection remains unchanged.");
        }
    }

    function focusCurrentControl() {
        if (!opened) return;
        if (!available || effectiveChallengeKind === "security-key"
                || effectiveChallengeKind === "rate-limited") {
            cancelButton.forceActiveFocus();
        } else if (initialMode) {
            appleIdField.forceActiveFocus();
        } else if (codeMode) {
            challengeField.forceActiveFocus();
        } else {
            actionButton.forceActiveFocus();
        }
    }
    function revealFocused(item) {
        Qt.callLater(() => {
            if (!root.opened || !item.activeFocus) return;
            const flick = scroll.contentItem;
            const y = item.mapToItem(flick.contentItem, 0, 0).y;
            const top = flick.contentY;
            const maximum = Math.max(0, flick.contentHeight - flick.height);
            if (y < top) flick.contentY = Math.max(0, y - 12);
            else if (y + item.height > top + flick.height)
                flick.contentY = Math.min(maximum, y + item.height - flick.height + 12);
        });
    }

    onAboutToHide: clearAllInputs()
    onRejected: cancelRequested()
    onOpened: Qt.callLater(focusCurrentControl)
    onChallengeKindChanged: {
        clearSensitiveInputs();
        if (effectiveChallengeKind === "none" && savedPasswordAvailable)
            retainPassword.checked = true;
        Qt.callLater(focusCurrentControl);
    }
    onAvailableChanged: {
        if (!available) clearSensitiveInputs();
        Qt.callLater(focusCurrentControl);
    }

    background: Rectangle {
        radius: 18
        color: ShellTheme.floating
        border.width: 1
        border.color: ShellTheme.outline
    }

    header: ColumnLayout {
        width: parent ? parent.width : implicitWidth
        spacing: 6

        Label {
            Layout.fillWidth: true
            leftPadding: 20
            rightPadding: 20
            topPadding: 18
            text: qsTr("Connect iCloud Drive")
            textFormat: Text.PlainText
            font.pixelSize: 22
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 8
            spacing: 8

            Label {
                id: experimentalBadge
                objectName: "onlineAccountsICloudDriveExperimentalBadge"
                text: qsTr("Experimental")
                textFormat: Text.PlainText
                color: ShellTheme.warningContainerForeground
                font.pixelSize: 12
                font.weight: Font.DemiBold
                leftPadding: 8
                rightPadding: 8
                topPadding: 4
                bottomPadding: 4
                background: Rectangle {
                    radius: 8
                    color: ShellTheme.warningContainer
                    border.color: ShellTheme.warningOutline
                }
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Experimental iCloud Drive adapter")
            }

            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: qsTr("Adapter managed separately")
                textFormat: Text.PlainText
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
            }
        }
    }

    contentItem: ScrollView {
        id: scroll
        objectName: "onlineAccountsICloudDriveScroll"
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical.policy: ScrollBar.AsNeeded
        LayoutMirroring.enabled: root.mirrorLayout
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 14

            Frame {
                Layout.fillWidth: true
                padding: 14
                background: Rectangle {
                    radius: 14
                    color: ShellTheme.primaryContainer
                    border.color: ShellTheme.primary
                }
                contentItem: RowLayout {
                    spacing: 12
                    AccountProviderIcon {
                        provider: "icloud"
                        Layout.preferredWidth: 42
                        Layout.preferredHeight: 42
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("iCloud Drive connects separately")
                            textFormat: Text.PlainText
                            color: ShellTheme.primaryContainerForeground
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Your existing iCloud Calendar and Email connections are not changed by this connection or its status.")
                            textFormat: Text.PlainText
                            color: ShellTheme.primaryContainerForeground
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            Frame {
                Layout.fillWidth: true
                padding: 14
                background: Rectangle {
                    radius: 14
                    color: ShellTheme.warningContainer
                    border.color: ShellTheme.warningOutline
                }
                contentItem: Label {
                    text: qsTr("This experimental connection uses a qualified rclone worker and Apple’s private iCloud Drive interfaces, which Apple can change without notice. Enter your Apple Account password—not an app-specific password—and complete two-factor approval. HyprShelld performs bounded Drive service/session validation only. It does not fetch root metadata or list, download, upload, rename, delete, mount, sync, or index files.")
                    textFormat: Text.PlainText
                    color: ShellTheme.warningContainerForeground
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }
            }

            Label {
                objectName: "onlineAccountsICloudDriveDependencyWarning"
                Layout.fillWidth: true
                visible: !root.available
                text: qsTr("Experimental iCloud Drive requires exactly rclone 1.75.1 at /usr/bin/rclone. Install that supported package, then refresh Online Accounts. HyprShelld does not install, update, sign in to, or import your global rclone configuration.")
                textFormat: Text.PlainText
                color: ShellTheme.warning
                wrapMode: Text.Wrap
                Accessible.role: Accessible.AlertMessage
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: root.initialMode
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Apple Account email")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                ShellTextField {
                    id: appleIdField
                    objectName: "onlineAccountsICloudDriveAppleId"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    maximumLength: 254
                    enabled: root.available && !root.busy
                    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: qsTr("Apple Account email")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                    onAccepted: if (enabled) primaryPasswordField.forceActiveFocus()
                }

                Label {
                    Layout.fillWidth: true
                    text: root.savedPasswordAvailable
                        ? qsTr("Apple Account password (optional)") : qsTr("Apple Account password")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                ShellTextField {
                    id: primaryPasswordField
                    objectName: "onlineAccountsICloudDrivePrimaryPassword"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    maximumLength: 1024
                    enabled: root.available && !root.busy
                    echoMode: TextInput.Password
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: qsTr("Apple Account password")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
                Label {
                    Layout.fillWidth: true
                    text: root.savedPasswordAvailable
                        ? qsTr("Leave this blank to use the primary Apple Account password already saved in Secret Service. Entering a new primary password replaces the saved one after a successful connection. An app-specific password does not authorize iCloud Drive.")
                        : qsTr("Use your primary Apple Account password here. An app-specific password works for Calendar or Email but does not authorize iCloud Drive.")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Use this experimental primary-password flow only in a trusted local desktop session. It is not isolated from malicious software already running as your Unix user.")
                    textFormat: Text.PlainText
                    color: ShellTheme.warning
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }

                ShellCheckBox {
                    id: retainPassword
                    objectName: "onlineAccountsICloudDriveRetainPassword"
                    Layout.fillWidth: true
                    implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
                    checked: false
                    enabled: root.available && !root.busy
                    text: root.savedPasswordAvailable
                        ? qsTr("Keep my saved Apple Account password for reconnect")
                        : qsTr("Keep my Apple Account password for reconnect")
                    Accessible.name: text
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
                Label {
                    Layout.fillWidth: true
                    text: retainPassword.checked
                        ? qsTr("HyprShelld will retain the password only in Secret Service. Apple’s session or trust can still expire, and two-factor approval may be required again.")
                        : root.savedPasswordAvailable && primaryPasswordField.text.length === 0
                            ? qsTr("The saved password will be used for this attempt, then forgotten after a successful connection. Future reconnects will ask for it again.")
                            : qsTr("The password is kept only for this connection attempt. Reconnecting will ask for it again.")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !root.initialMode
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    text: root.effectiveChallengeKind === "two-factor" ? qsTr("Two-factor approval required")
                        : root.effectiveChallengeKind === "sms" ? qsTr("SMS verification required")
                        : root.effectiveChallengeKind === "adp" ? qsTr("Approve iCloud Data web access")
                        : root.effectiveChallengeKind === "terms" ? qsTr("Apple terms require attention")
                        : root.effectiveChallengeKind === "rate-limited" ? qsTr("Sign-in temporarily limited")
                        : qsTr("Security-key flow not supported")
                    textFormat: Text.PlainText
                    color: root.effectiveChallengeKind === "rate-limited"
                        || root.effectiveChallengeKind === "security-key"
                        ? ShellTheme.error : ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.Heading
                }
                Label {
                    Layout.fillWidth: true
                    text: root.challengeDescription()
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.codeMode
                    text: root.effectiveChallengeKind === "sms"
                        ? qsTr("SMS verification code") : qsTr("Two-factor verification code")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                ShellTextField {
                    id: challengeField
                    objectName: "onlineAccountsICloudDriveChallenge"
                    Layout.fillWidth: true
                    visible: root.codeMode
                    implicitHeight: 44
                    maximumLength: 6
                    enabled: root.available && !root.busy
                    echoMode: TextInput.Password
                    inputMethodHints: Qt.ImhDigitsOnly | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                    validator: RegularExpressionValidator { regularExpression: /^[0-9]{6}$/ }
                    Accessible.name: root.effectiveChallengeKind === "sms"
                        ? qsTr("SMS verification code") : qsTr("Two-factor verification code")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                    onAccepted: if (root.challengeInputValid && actionButton.enabled) actionButton.clicked()
                }

                ShellButton {
                    objectName: "onlineAccountsICloudDriveUseSms"
                    Layout.fillWidth: true
                    visible: root.smsFallbackAvailable
                    text: qsTr("Send a code by SMS instead")
                    implicitHeight: 44
                    flat: true
                    enabled: root.available && !root.busy
                    Accessible.name: qsTr("Request an SMS verification code")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                    onClicked: if (enabled && root.opened) root.challengeSubmitted("sms")
                }
                Label {
                    objectName: "onlineAccountsICloudDriveSmsLimit"
                    Layout.fillWidth: true
                    visible: root.smsFallbackAvailable
                    text: qsTr("SMS fallback currently supports Apple Accounts with one trusted phone number. Accounts that require choosing between multiple numbers must use trusted-device approval instead.")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }

                ShellButton {
                    objectName: "onlineAccountsICloudDriveAppleSite"
                    Layout.fillWidth: true
                    visible: root.effectiveChallengeKind === "adp"
                        || root.effectiveChallengeKind === "terms"
                    text: root.effectiveChallengeKind === "terms"
                        ? qsTr("Open Apple Account ↗") : qsTr("Open iCloud.com ↗")
                    implicitHeight: 44
                    flat: true
                    enabled: !root.busy
                    Accessible.name: root.effectiveChallengeKind === "terms"
                        ? qsTr("Open Apple Account in the default browser")
                        : qsTr("Open iCloud.com in the default browser")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                    onClicked: Qt.openUrlExternally(root.effectiveChallengeKind === "terms"
                        ? "https://account.apple.com/" : "https://www.icloud.com/")
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: root.busy
                spacing: 10
                BusyIndicator {
                    running: root.busy
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    Accessible.ignored: true
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Waiting for the experimental iCloud Drive connection check…")
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.StaticText
                }
            }
        }
    }

    footer: Item {
        implicitHeight: 68
        LayoutMirroring.enabled: root.mirrorLayout
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            ShellButton {
                id: cancelButton
                objectName: "onlineAccountsICloudDriveCancel"
                text: qsTr("Cancel")
                implicitHeight: 44
                onClicked: root.reject()
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                id: actionButton
                objectName: "onlineAccountsICloudDriveAction"
                visible: root.initialMode || root.codeMode || root.retryMode
                text: root.busy ? qsTr("Working…")
                    : root.initialMode ? qsTr("Check and connect")
                    : root.codeMode ? qsTr("Verify code") : qsTr("Retry")
                implicitHeight: 44
                highlighted: true
                enabled: root.available && !root.busy && (root.initialMode
                    ? root.initialInputValid : root.codeMode ? root.challengeInputValid : root.retryMode)
                Accessible.name: text
                onClicked: {
                    if (!enabled || !root.opened) return;
                    if (root.initialMode) {
                        const identifier = appleIdField.text.trim();
                        const password = primaryPasswordField.text;
                        const retain = retainPassword.checked;
                        root.connectRequested(identifier, password, retain);
                        root.clearSensitiveInputs();
                    } else if (root.codeMode) {
                        const value = challengeField.text;
                        root.challengeSubmitted(value);
                        challengeField.text = "";
                    } else {
                        root.retryRequested();
                    }
                }
            }
        }
    }
}
