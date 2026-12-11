pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellDialog {
    id: root
    objectName: "onlineAccountsProtonDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(610, Math.max(300, parent ? parent.width - 32 : 610))
    height: Math.min(700, Math.max(360, parent ? parent.height - 32 : 700))
    padding: 20
    modal: true
    closePolicy: Popup.CloseOnEscape
    font.family: ShellTheme.fontFamily
    background: Rectangle {
        radius: 18
        color: ShellTheme.floating
        border.width: 1
        border.color: ShellTheme.outline
    }

    property string serviceKind: "email"
    property string reconnectAccountId: ""
    property bool controlsEnabled: false
    property bool mailAvailable: false
    property bool driveAvailable: false
    property bool mirrorLayout: false
    readonly property bool emailMode: serviceKind === "email"
    readonly property string normalizedFingerprint: certificateField.text
        .replace(/[^0-9A-Fa-f]/g, "").toLowerCase()
    readonly property bool fingerprintValid: /^[0-9a-f]{64}$/.test(normalizedFingerprint)
    readonly property bool mailInputValid: emailMode && mailAvailable
        && loginField.text.trim().length > 0 && bridgePassword.text.length > 0
        && imapPort.value > 0 && smtpPort.value > 0 && fingerprintValid

    signal mailConnectRequested(string reconnectAccountId, string mailboxIdentity,
        string bridgePassword, int imapPort, string imapSecurity,
        int smtpPort, string smtpSecurity, string certificateSha256)
    signal driveConnectRequested(string reconnectAccountId)

    function openFor(kind, reconnectId) {
        serviceKind = kind === "files" ? "files" : "email";
        reconnectAccountId = reconnectId || "";
        resetSensitiveInputs();
        open();
    }
    function resetSensitiveInputs() {
        loginField.text = "";
        bridgePassword.text = "";
        certificateField.text = "";
        imapPort.value = 1143;
        smtpPort.value = 1025;
        imapSecurity.currentIndex = 1;
        smtpSecurity.currentIndex = 1;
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
    onAboutToHide: resetSensitiveInputs()
    onOpened: Qt.callLater(() => {
        if (!root.opened) return;
        if (root.emailMode && loginField.visible) loginField.forceActiveFocus();
        else linkButton.forceActiveFocus();
    })

    header: ColumnLayout {
        width: parent ? parent.width : implicitWidth
        spacing: 4
        Label {
            Layout.fillWidth: true
            leftPadding: 20; rightPadding: 20; topPadding: 18
            text: root.emailMode ? qsTr("Connect Proton Mail Bridge") : qsTr("Link Proton Drive CLI")
            font.pixelSize: 22
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }
        Label {
            Layout.fillWidth: true
            leftPadding: 20; rightPadding: 20; bottomPadding: 8
            text: qsTr("Official companion · managed separately")
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
    }

    contentItem: ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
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
                        provider: "proton"
                        Layout.preferredWidth: 42
                        Layout.preferredHeight: 42
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            text: root.emailMode ? qsTr("Proton Mail stays signed in through Bridge")
                                : qsTr("Proton Drive stays signed in through its CLI")
                            color: ShellTheme.primaryContainerForeground
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: root.emailMode
                                ? qsTr("HyprShelld checks the local encrypted IMAP and SMTP endpoints. It never receives your Proton password, two-factor code or cloud token.")
                                : qsTr("HyprShelld checks the existing current-user CLI session. It never copies its token, lists files or changes the CLI keyring entry.")
                            color: ShellTheme.primaryContainerForeground
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: root.emailMode && !root.mailAvailable
                text: qsTr("Proton Mail Bridge 3.26.0 or 3.27.0 was not found as a trusted system executable. Install and sign in to the official Bridge first, then return here.")
                color: ShellTheme.warning
                wrapMode: Text.Wrap
                Accessible.role: Accessible.AlertMessage
            }
            Label {
                Layout.fillWidth: true
                visible: !root.emailMode && !root.driveAvailable
                text: qsTr("The qualified Proton Drive CLI 0.8.0 was not found. Install it from Proton, sign in from a terminal, then return here to link the existing session.")
                color: ShellTheme.warning
                wrapMode: Text.Wrap
                Accessible.role: Accessible.AlertMessage
            }
            ShellButton {
                Layout.fillWidth: true
                text: root.emailMode ? qsTr("Open Proton Mail Bridge instructions ↗")
                    : qsTr("Open Proton Drive CLI instructions ↗")
                implicitHeight: 44
                flat: true
                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                onClicked: Qt.openUrlExternally(root.emailMode
                    ? "https://proton.me/support/bridge-for-linux"
                    : "https://proton.me/support/drive-cli")
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: root.emailMode
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Mailbox address or Bridge username")
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                ShellTextField {
                    id: loginField
                    objectName: "onlineAccountsProtonMailbox"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    maximumLength: 1024
                    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: qsTr("Proton Bridge mailbox address or username")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                    onAccepted: bridgePassword.forceActiveFocus()
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Bridge-generated password")
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                ShellTextField {
                    id: bridgePassword
                    objectName: "onlineAccountsProtonBridgePassword"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    maximumLength: 4096
                    echoMode: TextInput.Password
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: qsTr("Bridge-generated local password")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Copy this credential from Bridge. Never enter your normal Proton account password here.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: width >= 460 ? 2 : 1
                    columnSpacing: 12
                    rowSpacing: 10
                    ColumnLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("IMAP port"); color: ShellTheme.onSurface }
                        ShellSpinBox {
                            id: imapPort
                            objectName: "onlineAccountsProtonImapPort"
                            Layout.fillWidth: true
                            from: 1; to: 65535; value: 1143; editable: true
                            implicitHeight: 44
                            Accessible.name: qsTr("Proton Bridge IMAP port")
                            onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                        }
                        ShellComboBox {
                            id: imapSecurity
                            objectName: "onlineAccountsProtonImapSecurity"
                            Layout.fillWidth: true
                            model: [qsTr("Implicit TLS"), qsTr("Required STARTTLS")]
                            currentIndex: 1
                            implicitHeight: 44
                            Accessible.name: qsTr("Proton Bridge IMAP transport security")
                            onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("SMTP port"); color: ShellTheme.onSurface }
                        ShellSpinBox {
                            id: smtpPort
                            objectName: "onlineAccountsProtonSmtpPort"
                            Layout.fillWidth: true
                            from: 1; to: 65535; value: 1025; editable: true
                            implicitHeight: 44
                            Accessible.name: qsTr("Proton Bridge SMTP port")
                            onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                        }
                        ShellComboBox {
                            id: smtpSecurity
                            objectName: "onlineAccountsProtonSmtpSecurity"
                            Layout.fillWidth: true
                            model: [qsTr("Implicit TLS"), qsTr("Required STARTTLS")]
                            currentIndex: 1
                            implicitHeight: 44
                            Accessible.name: qsTr("Proton Bridge SMTP transport security")
                            onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Bridge certificate SHA-256 fingerprint")
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Export Bridge's TLS certificate, then calculate it with “openssl x509 -in cert.pem -noout -fingerprint -sha256”. Never select or paste key.pem.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                ShellTextField {
                    id: certificateField
                    objectName: "onlineAccountsProtonCertificate"
                    Layout.fillWidth: true
                    implicitHeight: 44
                    maximumLength: 96
                    placeholderText: qsTr("64 hexadecimal characters")
                    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: qsTr("Bridge certificate SHA-256 fingerprint")
                    Accessible.description: fingerprintStatus.text
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
                Label {
                    id: fingerprintStatus
                    objectName: "onlineAccountsProtonCertificateStatus"
                    Layout.fillWidth: true
                    text: root.fingerprintValid || certificateField.text.length === 0
                        ? qsTr("The exact pin allows Bridge's local self-signed certificate without weakening certificate checks for any other mail server.")
                        : qsTr("Enter the complete SHA-256 fingerprint calculated from the certificate exported by Bridge.")
                    color: root.fingerprintValid || certificateField.text.length === 0
                        ? ShellTheme.onSurfaceMuted : ShellTheme.error
                    wrapMode: Text.Wrap
                    Accessible.role: root.fingerprintValid || certificateField.text.length === 0
                        ? Accessible.StaticText : Accessible.AlertMessage
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !root.emailMode
                spacing: 10
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Before linking")
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Run “proton-drive auth login” yourself and finish Proton's browser sign-in. Version 0.8.0 has one credential slot per Linux user, so this link represents that one CLI session and is kept separate from Proton Mail.")
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Linking performs one bounded root metadata check. It does not list filenames, download files, mount storage, enable synchronization or turn on Searchd indexing.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Unlinking or removing this entry only removes HyprShelld's local reference. It does not sign out, stop the companion, delete its keyring entry or revoke your Proton session.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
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
                text: qsTr("Cancel")
                implicitHeight: 44
                onClicked: root.reject()
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                id: linkButton
                objectName: "onlineAccountsProtonConnect"
                text: root.emailMode ? qsTr("Check and connect") : qsTr("Check and link")
                implicitHeight: 44
                highlighted: true
                enabled: root.controlsEnabled && (root.emailMode ? root.mailInputValid : root.driveAvailable)
                onClicked: {
                    if (!enabled || !root.opened) return;
                    const reconnect = root.reconnectAccountId;
                    if (root.emailMode) {
                        const identity = loginField.text.trim();
                        const password = bridgePassword.text;
                        const incomingPort = imapPort.value;
                        const incomingSecurity = imapSecurity.currentIndex === 0 ? "implicit-tls" : "starttls-required";
                        const outgoingPort = smtpPort.value;
                        const outgoingSecurity = smtpSecurity.currentIndex === 0 ? "implicit-tls" : "starttls-required";
                        const fingerprint = root.normalizedFingerprint;
                        root.close();
                        root.mailConnectRequested(reconnect, identity, password, incomingPort,
                            incomingSecurity, outgoingPort, outgoingSecurity, fingerprint);
                    } else {
                        root.close();
                        root.driveConnectRequested(reconnect);
                    }
                }
            }
        }
    }
}
