pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsDialog {
    id: root
    objectName: "onlineAccountsMailDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(650, Math.max(300, parent ? parent.width - 32 : 650))
    height: Math.min(720, Math.max(360, parent ? parent.height - 32 : 720))
    modal: true
    closePolicy: Popup.CloseOnEscape
    font.family: ShellTheme.fontFamily

    property bool controlsEnabled: false
    property bool mirrorLayout: false
    property string accountId: ""
    property string provider: "custom"
    property string providerLabel: qsTr("Custom server")
    readonly property bool fixedEndpoints: ["icloud", "yahoo", "fastmail", "mailbox"].indexOf(provider) >= 0
    signal connectRequested(string accountId, string provider,
        string incomingHost, int incomingPort, string incomingSecurity,
        string incomingLogin, string incomingPassword,
        string outgoingHost, int outgoingPort, string outgoingSecurity,
        string outgoingLogin, string outgoingPassword)

    title: accountId.length > 0 ? qsTr("Connect %1 email").arg(providerLabel)
        : qsTr("Add %1 email").arg(providerLabel)

    function preset(value) {
        switch (value) {
        case "icloud": return { incomingHost: "imap.mail.me.com", incomingPort: 993,
            incomingSecurity: "implicit-tls", outgoingHost: "smtp.mail.me.com", outgoingPort: 587,
            outgoingSecurity: "starttls-required" };
        case "yahoo": return { incomingHost: "imap.mail.yahoo.com", incomingPort: 993,
            incomingSecurity: "implicit-tls", outgoingHost: "smtp.mail.yahoo.com", outgoingPort: 465,
            outgoingSecurity: "implicit-tls" };
        case "fastmail": return { incomingHost: "imap.fastmail.com", incomingPort: 993,
            incomingSecurity: "implicit-tls", outgoingHost: "smtp.fastmail.com", outgoingPort: 465,
            outgoingSecurity: "implicit-tls" };
        case "mailbox": return { incomingHost: "imap.mailbox.org", incomingPort: 993,
            incomingSecurity: "implicit-tls", outgoingHost: "smtp.mailbox.org", outgoingPort: 465,
            outgoingSecurity: "implicit-tls" };
        default: return { incomingHost: "", incomingPort: 993, incomingSecurity: "implicit-tls",
            outgoingHost: "", outgoingPort: 465, outgoingSecurity: "implicit-tls" };
        }
    }
    function securityIndex(value) { return value === "starttls-required" ? 1 : 0; }
    function openFor(targetAccountId, targetProvider, label, connection, defaultLogin) {
        accountId = targetAccountId || "";
        provider = targetProvider || "custom";
        providerLabel = label || qsTr("Custom server");
        const defaults = preset(provider);
        const incoming = connection && connection.incoming ? connection.incoming : null;
        const outgoing = connection && connection.outgoing ? connection.outgoing : null;
        incomingHost.text = incoming ? incoming.host : defaults.incomingHost;
        incomingPort.text = String(incoming ? incoming.port : defaults.incomingPort);
        incomingSecurity.currentIndex = securityIndex(incoming ? incoming.security : defaults.incomingSecurity);
        incomingLogin.text = incoming ? incoming.loginName : (defaultLogin || "");
        incomingPassword.text = "";
        outgoingHost.text = outgoing ? outgoing.host : defaults.outgoingHost;
        outgoingPort.text = String(outgoing ? outgoing.port : defaults.outgoingPort);
        outgoingSecurity.currentIndex = securityIndex(outgoing ? outgoing.security : defaults.outgoingSecurity);
        separateOutgoing.checked = Boolean(outgoing && incoming && outgoing.loginName !== incoming.loginName);
        outgoingLogin.text = outgoing ? outgoing.loginName : (defaultLogin || "");
        outgoingPassword.text = "";
        open();
    }
    function clearSecrets() {
        incomingPassword.text = "";
        outgoingPassword.text = "";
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
    onClosed: clearSecrets()
    onOpened: Qt.callLater(() => { if (opened) incomingLogin.forceActiveFocus(); })

    contentItem: SettingsScrollView {
        id: scroll
        LayoutMirroring.enabled: root.mirrorLayout
        LayoutMirroring.childrenInherit: true
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                AccountProviderIcon {
                    provider: root.provider
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 38
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: root.providerLabel
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Encrypted IMAP and SMTP authentication check")
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Incoming mail")
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
                Accessible.role: Accessible.Heading
            }
            GridLayout {
                Layout.fillWidth: true
                columns: width >= 470 ? 3 : 1
                columnSpacing: 8; rowSpacing: 8
                ShellTextField {
                    id: incomingHost
                    objectName: "onlineAccountsIncomingHost"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    placeholderText: qsTr("IMAP server")
                    maximumLength: 253
                    readOnly: root.fixedEndpoints
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                    Accessible.name: qsTr("Incoming IMAP server")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
                ShellTextField {
                    id: incomingPort
                    objectName: "onlineAccountsIncomingPort"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    placeholderText: qsTr("Port")
                    maximumLength: 5
                    readOnly: root.fixedEndpoints
                    inputMethodHints: Qt.ImhDigitsOnly
                    validator: IntValidator { bottom: 1; top: 65535 }
                    Accessible.name: qsTr("Incoming server port")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
                ShellComboBox {
                    id: incomingSecurity
                    objectName: "onlineAccountsIncomingSecurity"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    enabled: !root.fixedEndpoints
                    model: [qsTr("Implicit TLS"), qsTr("Require STARTTLS")]
                    Accessible.name: qsTr("Incoming transport security")
                    property string securityValue: currentIndex === 1 ? "starttls-required" : "implicit-tls"
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
            }
            ShellTextField {
                id: incomingLogin
                objectName: "onlineAccountsIncomingLogin"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                placeholderText: qsTr("Incoming username or email")
                maximumLength: 1024
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                Accessible.name: qsTr("Incoming mail username")
                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
            }
            ShellTextField {
                id: incomingPassword
                objectName: "onlineAccountsIncomingPassword"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                placeholderText: qsTr("App password")
                maximumLength: 4096
                echoMode: TextInput.Password
                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                Accessible.name: qsTr("Incoming mail app password")
                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
            }

            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
            Label {
                Layout.fillWidth: true
                text: qsTr("Outgoing mail")
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
                Accessible.role: Accessible.Heading
            }
            GridLayout {
                Layout.fillWidth: true
                columns: width >= 470 ? 3 : 1
                columnSpacing: 8; rowSpacing: 8
                ShellTextField {
                    id: outgoingHost
                    objectName: "onlineAccountsOutgoingHost"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    placeholderText: qsTr("SMTP server")
                    maximumLength: 253
                    readOnly: root.fixedEndpoints
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                    Accessible.name: qsTr("Outgoing SMTP server")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
                ShellTextField {
                    id: outgoingPort
                    objectName: "onlineAccountsOutgoingPort"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    placeholderText: qsTr("Port")
                    maximumLength: 5
                    readOnly: root.fixedEndpoints
                    inputMethodHints: Qt.ImhDigitsOnly
                    validator: IntValidator { bottom: 1; top: 65535 }
                    Accessible.name: qsTr("Outgoing server port")
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
                ShellComboBox {
                    id: outgoingSecurity
                    objectName: "onlineAccountsOutgoingSecurity"
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    enabled: !root.fixedEndpoints
                    model: [qsTr("Implicit TLS"), qsTr("Require STARTTLS")]
                    Accessible.name: qsTr("Outgoing transport security")
                    property string securityValue: currentIndex === 1 ? "starttls-required" : "implicit-tls"
                    onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
                }
            }
            ShellCheckBox {
                id: separateOutgoing
                objectName: "onlineAccountsSeparateOutgoing"
                Layout.fillWidth: true
                text: qsTr("Outgoing mail uses a different username or password")
                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
            }
            ShellTextField {
                id: outgoingLogin
                objectName: "onlineAccountsOutgoingLogin"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: separateOutgoing.checked
                placeholderText: qsTr("Outgoing username or email")
                maximumLength: 1024
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                Accessible.name: qsTr("Outgoing mail username")
                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
            }
            ShellTextField {
                id: outgoingPassword
                objectName: "onlineAccountsOutgoingPassword"
                Layout.fillWidth: true; Layout.minimumWidth: 0
                visible: separateOutgoing.checked
                placeholderText: qsTr("Outgoing app password")
                maximumLength: 4096
                echoMode: TextInput.Password
                inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                Accessible.name: qsTr("Outgoing mail app password")
                onActiveFocusChanged: if (activeFocus) root.revealFocused(this)
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: disclosure.implicitHeight + 24
                radius: 12
                color: ShellTheme.primaryContainer
                Label {
                    id: disclosure
                    anchors.fill: parent; anchors.margins: 12
                    text: qsTr("HyprShelld verifies encrypted IMAP and SMTP authentication once, then saves the dedicated credential in your system keyring. It does not download messages, send a test email, or start a mail application or background mail service. Use an app-specific password when your provider offers one; do not enter a two-factor code.")
                    color: ShellTheme.primaryContainerForeground
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    footer: SettingsDialog.Actions {
        LayoutMirroring.enabled: root.mirrorLayout
        LayoutMirroring.childrenInherit: true
        ShellButton {
            text: qsTr("Cancel")
            implicitHeight: 44
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        ShellButton {
            objectName: "onlineAccountsMailConnect"
            text: root.accountId.length > 0 ? qsTr("Connect email") : qsTr("Add email account")
            implicitHeight: 44
            highlighted: true
            enabled: root.controlsEnabled && incomingHost.text.trim().length > 0
                && outgoingHost.text.trim().length > 0 && incomingPort.acceptableInput
                && outgoingPort.acceptableInput && incomingLogin.text.trim().length > 0
                && incomingPassword.text.length > 0
                && (!separateOutgoing.checked || (outgoingLogin.text.trim().length > 0 && outgoingPassword.text.length > 0))
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        onRejected: root.reject()
        onAccepted: {
            if (!root.controlsEnabled) return;
            const inPassword = incomingPassword.text;
            const outPassword = separateOutgoing.checked ? outgoingPassword.text : inPassword;
            const outLogin = separateOutgoing.checked ? outgoingLogin.text.trim() : incomingLogin.text.trim();
            root.connectRequested(root.accountId, root.provider,
                incomingHost.text.trim(), Number(incomingPort.text), incomingSecurity.securityValue,
                incomingLogin.text.trim(), inPassword,
                outgoingHost.text.trim(), Number(outgoingPort.text), outgoingSecurity.securityValue,
                outLogin, outPassword);
            root.clearSecrets();
            root.close();
        }
    }
}
