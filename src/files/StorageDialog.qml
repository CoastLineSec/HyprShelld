pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root
    required property var storage
    required property var files
    required property var transfers
    property var pins: null
    readonly property bool active: panel.visible || editor.visible
    readonly property bool prompting: panel.visible && !!storage.prompt.target
    readonly property bool editing: prompting || editor.visible
    property string pinAddress: ""
    readonly property bool openingPin: !!pinAddress
    readonly property var candidate: network && !openingPin && pins && panel.visible && !prompting
        ? pins.candidate(address.text.trim() || (current?.kind === "share" ? current.address : "") || "") : ({})
    readonly property var existingPin: candidate.address ? lookupPin(candidate.address) : null
    property bool network: false
    property string warning: ""
    readonly property var saved: storage.prompt.accounts ?? []
    readonly property bool remembering: prompting && network && !!storage.prompt.canRemember && !guest.checked
    readonly property var account: remembering && accountChoice.currentIndex > 0
        ? saved[accountChoice.currentIndex - 1] : null
    readonly property int challenge: storage.prompt.challenge ?? 0
    readonly property bool reading: !!storage.prompt.reading
    readonly property var current: storage.items[locations.currentIndex]
    readonly property bool detaching: !network && !!(current?.canUnmount || current?.canEject)

    function lookupPin(target) {
        return pins?.items.find(item => item.address === target) ?? null;
    }
    function openPin(target) {
        if (active || !pins || storage.busy)
            return;
        pins.refresh();
        if (!lookupPin(target)) {
            warning = pins.error || qsTr("This shortcut is no longer available.");
            return;
        }
        warning = "";
        network = true;
        pinAddress = target;
        panel.open();
        storage.connectPin(target);
    }
    function editPin(target) {
        const item = lookupPin(target);
        if (item && !editing)
            editor.show(item, true);
    }
    function showNetwork() {
        warning = "";
        network = true;
        panel.open();
        storage.discover();
    }
    function showDevices() {
        network = false;
        panel.open();
        storage.devices();
    }
    function cancelEdit() {
        if (editor.visible) {
            editor.close();
            return;
        }
        storage.cancel();
        password.text = "";
    }
    function connectToAddress() {
        if (editing || storage.busy || !address.text.trim())
            return;
        storage.connectAddress(address.text);
        address.clear();
    }
    function activateSelection() {
        const item = current;
        if (storage.busy || !item)
            return;
        const action = item.kind === "server" ? "browse"
                     : item.kind === "share" ? "connect" : item.mounted ? "open" : "mount";
        storage.activate(item.id, action);
    }

    Connections {
        target: root.storage
        enabled: panel.visible
        function onCredentialWarning(message) { root.warning = message; }
        function onOpenRequested(path) {
            panel.close();
            root.files.navigate(path);
        }
    }

    onChallengeChanged: {
        lifetime.currentIndex = 0;
        accountChoice.currentIndex = 0;
        password.text = "";
        guest.checked = false;
        user.text = storage.prompt.user ?? "";
        domain.text = storage.prompt.domain ?? "";
        if (challenge && storage.prompt.target)
            Qt.callLater(() => {
                if (prompting && !guest.checked && !account && !reading) {
                    const target = user.visible && !user.text ? user : password;
                    if (target.visible)
                        target.forceActiveFocus();
                }
            });
    }

    component Line: Label {
        Layout.fillWidth: true
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        maximumLineCount: 3
        elide: Text.ElideRight
    }

    ShellAppDialog {
        id: panel
        objectName: "storageDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(644, (parent?.width ?? root.width) - 24)
        height: Math.min(root.openingPin && !root.prompting ? implicitHeight : 524, (parent?.height ?? root.height) - 24)
        title: root.prompting ? (root.network ? qsTr("Connect to a share") : qsTr("Unlock device"))
            : root.openingPin ? qsTr("Network shortcut")
            : root.network ? qsTr("Network") : qsTr("Devices")
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        onOpened: {
            if (!root.prompting)
                (root.openingPin ? refresh : locations).forceActiveFocus();
        }
        onClosed: {
            password.text = "";
            user.clear();
            domain.clear();
            address.clear();
            root.storage.close();
            root.pinAddress = "";
        }

        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                visible: !root.prompting && !root.openingPin && root.network
                ShellTextField {
                    id: address
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    objectName: "storageAddress"
                    placeholderText: qsTr("Server name or smb://server/share")
                    Accessible.name: qsTr("Server name or SMB address")
                    maximumLength: 1024
                    onAccepted: root.connectToAddress()
                }
                ShellButton {
                    objectName: "storageConnect"
                    text: qsTr("Connect")
                    enabled: !!address.text.trim() && !root.storage.busy
                    onClicked: root.connectToAddress()
                }
            }
            RowLayout {
                visible: !root.prompting && !root.openingPin && root.network && !!root.storage.server
                ShellButton {
                    text: qsTr("All servers")
                    enabled: !root.storage.busy
                    onClicked: root.storage.discover()
                }
                Line {
                    text: root.storage.server
                    font.weight: Font.DemiBold
                }
            }
            Line {
                visible: !root.prompting && root.openingPin
                font.weight: Font.DemiBold
                text: root.pinAddress
                elide: Text.ElideMiddle
            }
            Line {
                visible: !root.prompting && !!text
                objectName: "storageError"
                text: root.storage.error || root.warning
                color: ShellTheme.error
                Accessible.role: Accessible.AlertMessage
            }
            Line {
                visible: !root.prompting && root.storage.busy
                text: root.openingPin ? qsTr("Connecting…") : qsTr("Looking for locations…")
                color: ShellTheme.onSurfaceMuted
            }

            Item {
                visible: !root.prompting && root.openingPin
                Layout.fillHeight: true
            }
            ListView {
                id: locations
                objectName: "storageList"
                visible: !root.prompting && !root.openingPin
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: root.storage.items
                enabled: !root.storage.busy
                Accessible.name: panel.title
                ScrollBar.vertical: ShellScrollBar {}
                Keys.onReturnPressed: root.activateSelection()
                Keys.onEnterPressed: root.activateSelection()
                Line {
                    anchors.centerIn: parent
                    width: Math.max(0, parent.width - 24)
                    horizontalAlignment: Text.AlignHCenter
                    visible: !locations.count && !root.storage.busy && !root.storage.error
                    text: !root.network ? qsTr("No devices found. Check the connection or GVfs volume monitor.")
                        : root.storage.server ? qsTr("No shares found. Try a complete SMB address.")
                        : qsTr("No servers found. You can still connect by name.")
                    color: ShellTheme.onSurfaceMuted
                }

                delegate: ShellItemDelegate {
                    id: row
                    required property int index
                    required property var modelData
                    objectName: "storageItem-" + index
                    width: Math.max(0, locations.width - 12)
                    height: ControlMetrics.precise ? 60 : 70
                    selectedOption: ListView.isCurrentItem
                    Accessible.name: modelData.name + " " + modelData.detail
                    onClicked: {
                        address.clear();
                        locations.currentIndex = index;
                        locations.forceActiveFocus();
                    }
                    contentItem: RowLayout {
                        spacing: 12
                        FileIcon {
                            name: row.modelData.kind === "share" ? "folder"
                                : row.modelData.kind === "server" ? "desktop" : "drive"
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Line {
                                text: row.modelData.name
                                font.weight: Font.DemiBold
                                maximumLineCount: 1
                            }
                            Line {
                                text: row.modelData.detail
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                maximumLineCount: 1
                                elide: Text.ElideMiddle
                            }
                        }
                        Label {
                            visible: !root.network && panel.width > 460
                            color: ShellTheme.onSurfaceMuted
                            text: row.modelData.mounted ? qsTr("Mounted") : qsTr("Not mounted")
                        }
                    }
                }
            }

            ShellScrollView {
                id: form
                visible: root.prompting
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                clip: true
                revealFocus: true
                ColumnLayout {
                    width: form.availableWidth
                    spacing: 10
                    Line {
                        text: root.storage.prompt.target ?? ""
                        font.weight: Font.DemiBold
                    }
                    Line {
                        visible: root.network
                        text: qsTr("Check the server and share before signing in.")
                        color: ShellTheme.onSurfaceMuted
                    }
                    Line {
                        objectName: "storageKeyringError"
                        visible: root.remembering && !!text
                        text: root.storage.prompt.keyringError ?? ""
                        color: ShellTheme.error
                        Accessible.role: Accessible.AlertMessage
                    }
                    ShellCheckBox {
                        id: guest
                        visible: !!root.storage.prompt.guest
                        text: qsTr("Connect as guest")
                        objectName: "storageGuest"
                        enabled: !root.reading
                        onCheckedChanged: {
                            password.text = "";
                            accountChoice.currentIndex = 0;
                            lifetime.currentIndex = 0;
                        }
                    }
                    ShellComboBox {
                        id: accountChoice
                        objectName: "storageAccount"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: root.remembering && root.saved.length > 0
                        enabled: !root.reading
                        Accessible.name: qsTr("Sign in as")
                        model: [qsTr("Enter a password")].concat(root.saved.map(entry => {
                            const userName = entry.domain ? entry.domain + "\\" + entry.user : entry.user;
                            return userName + "  ·  " + (entry.lifetime === "session" ? qsTr("Until logout") : qsTr("Permanent"));
                        }))
                        onActivated: password.text = ""
                    }
                    ShellTextField {
                        id: user
                        objectName: "storageUser"
                        Layout.fillWidth: true
                        visible: !!root.storage.prompt.needsUser && !guest.checked && !root.account
                        Accessible.name: qsTr("Username")
                        placeholderText: Accessible.name
                        maximumLength: 256
                    }
                    ShellTextField {
                        id: domain
                        Layout.fillWidth: true
                        visible: !!root.storage.prompt.needsDomain && !guest.checked && !root.account
                        Accessible.name: qsTr("Domain")
                        placeholderText: Accessible.name
                        maximumLength: 256
                    }
                    ShellTextField {
                        id: password
                        objectName: "storagePassword"
                        Layout.fillWidth: true
                        visible: !!root.storage.prompt.needsPassword && !guest.checked && !root.account
                        Accessible.name: qsTr("Password")
                        placeholderText: Accessible.name
                        echoMode: TextInput.Password
                        passwordMaskDelay: 0
                        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhHiddenText | Qt.ImhNoPredictiveText
                        maximumLength: 4096
                        onAccepted: if (signIn.enabled) signIn.submit()
                    }
                    ShellComboBox {
                        id: lifetime
                        objectName: "storageLifetime"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: root.remembering && !root.account
                        model: [qsTr("Never remember"), qsTr("Remember until logout"), qsTr("Remember permanently")]
                        Accessible.name: qsTr("Remember this sign-in")
                    }
                    Line {
                        visible: root.remembering
                        color: ShellTheme.onSurfaceMuted
                        text: root.account ? qsTr("Use this saved sign-in for the location above.")
                            : lifetime.currentIndex === 0 ? qsTr("Existing saved sign-ins stay unchanged.")
                            : qsTr("After sign-in, save or update this account in the desktop keyring. Manage it in Settings → Network.")
                    }
                }
            }

            Line {
                visible: !root.prompting && root.detaching && !!root.transfers.busy
                text: qsTr("Finish transfers before unmounting or ejecting a device.")
            }

            GridLayout {
                Layout.fillWidth: true
                visible: !root.prompting
                columns: panel.width >= 565 ? 5 : 2
                ShellButton {
                    Layout.fillWidth: true
                    id: refresh
                    objectName: "storageRefresh"
                    text: root.storage.busy ? qsTr("Stop") : root.openingPin ? qsTr("Retry") : qsTr("Refresh")
                    highlighted: root.openingPin && !root.storage.busy
                    onClicked: {
                        if (root.storage.busy)
                            root.storage.cancel();
                        else if (root.openingPin)
                            root.storage.connectPin(root.pinAddress);
                        else if (!root.network)
                            root.storage.devices();
                        else if (root.storage.server)
                            root.storage.connectAddress(root.storage.server);
                        else
                            root.storage.discover();
                    }
                }
                ShellButton {
                    Layout.fillWidth: true
                    objectName: "storagePin"
                    visible: !!root.candidate.address
                    enabled: !root.storage.busy
                    text: root.existingPin ? qsTr("Edit shortcut") : qsTr("Pin to sidebar")
                    onClicked: editor.show(root.existingPin || root.candidate, !!root.existingPin)
                }
                ShellButton {
                    Layout.fillWidth: true
                    visible: !!root.current?.canUnmount
                    enabled: !root.storage.busy && !root.transfers.busy
                    text: qsTr("Unmount")
                    onClicked: root.storage.activate(root.current.id, "unmount")
                }
                ShellButton {
                    Layout.fillWidth: true
                    visible: !!root.current?.canEject
                    enabled: !root.storage.busy && !root.transfers.busy
                    text: qsTr("Eject")
                    onClicked: root.storage.activate(root.current.id, "eject")
                }
                ShellButton {
                    Layout.fillWidth: true
                    text: qsTr("Close")
                    onClicked: panel.close()
                }
                ShellButton {
                    Layout.fillWidth: true
                    objectName: "storageOpen"
                    visible: !root.openingPin
                    highlighted: true
                    enabled: !root.storage.busy && !!root.current
                        && (root.network || !!root.current.mounted || !!root.current.canMount)
                    text: root.network ? (root.storage.server ? qsTr("Connect") : qsTr("Browse shares"))
                        : root.current?.mounted ? qsTr("Open") : qsTr("Mount")
                    onClicked: root.activateSelection()
                }
            }
            RowLayout {
                visible: root.prompting
                ShellButton {
                    Layout.fillWidth: true
                    text: qsTr("Cancel")
                    onClicked: root.cancelEdit()
                }
                ShellButton {
                    id: signIn
                    objectName: "storageSignIn"
                    Layout.fillWidth: true
                    highlighted: true
                    text: root.reading ? qsTr("Connecting…") : root.network ? qsTr("Connect") : qsTr("Unlock")
                    enabled: root.prompting && !root.reading && (!user.visible || !!user.text.trim())
                        && (!lifetime.visible || lifetime.currentIndex === 0 || password.text.length > 0)
                    function submit() {
                        if (root.account) {
                            root.storage.useSaved(root.account.id);
                            return;
                        }
                        const choice = lifetime.visible ? lifetime.currentIndex : 0;
                        root.storage.authenticate(user.text, domain.text, password.text, guest.checked,
                            choice === 1 ? "session" : choice === 2 ? "permanent" : "never");
                        password.text = "";
                    }
                    onClicked: submit()
                }
            }
        }
    }

    ShellAppDialog {
        id: editor
        objectName: "storagePinEditor"
        property string address: ""
        property bool existing: false
        property string error: ""
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(480, (parent?.width ?? root.width) - 24)
        height: Math.min(implicitHeight, (parent?.height ?? root.height) - 24)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: existing ? qsTr("Edit network shortcut") : qsTr("Pin to sidebar")

        function show(item, existingPin) {
            editor.address = item.address;
            name.text = item.label;
            existing = existingPin;
            error = "";
            open();
            name.forceActiveFocus();
            name.selectAll();
        }
        function submit(remove) {
            const saved = remove ? root.pins.remove(editor.address)
                : existing ? root.pins.rename(editor.address, name.text) : root.pins.pin(editor.address, name.text);
            if (saved)
                close();
            else
                error = root.pins.error;
        }

        contentItem: ColumnLayout {
            spacing: 10
            Line {
                text: editor.address
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
            }
            ShellTextField {
                id: name
                objectName: "storagePinName"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: qsTr("Shortcut name")
                placeholderText: Accessible.name
                maximumLength: 160
                onAccepted: if (save.enabled) editor.submit(false)
            }
            Line {
                text: editor.existing
                    ? qsTr("Removing this shortcut keeps the connection and any saved sign-ins.")
                    : qsTr("Only the name and address are saved. Open the shortcut to connect.")
                color: ShellTheme.onSurfaceMuted
            }
            Line {
                visible: !!text
                objectName: "storagePinError"
                text: editor.error
                color: ShellTheme.error
                Accessible.role: Accessible.AlertMessage
            }
            GridLayout {
                Layout.fillWidth: true
                columns: editor.existing && editor.width < 420 ? 2 : 3
                ShellButton {
                    objectName: "storagePinRemove"
                    Layout.fillWidth: true
                    Layout.columnSpan: editor.width < 420 ? 2 : 1
                    visible: editor.existing
                    text: qsTr("Remove shortcut")
                    onClicked: editor.submit(true)
                }
                ShellButton {
                    Layout.fillWidth: true
                    text: qsTr("Cancel")
                    onClicked: editor.close()
                }
                ShellButton {
                    id: save
                    objectName: "storagePinSave"
                    Layout.fillWidth: true
                    text: editor.existing ? qsTr("Rename") : qsTr("Pin")
                    enabled: !!name.text.trim()
                    highlighted: true
                    onClicked: editor.submit(false)
                }
            }
        }
    }
}
