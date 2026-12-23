pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root
    objectName: "networkCredentialsPage"
    required property var credentials
    signal backRequested()

    readonly property bool busy: credentials?.busy ?? false
    readonly property var entries: credentials?.items ?? []
    readonly property string error: credentials?.error ?? qsTr("Network credentials are unavailable.")
    background: Rectangle { color: ShellTheme.canvas }

    Component.onCompleted: if (credentials && !busy) credentials.refresh()
    onVisibleChanged: if (!visible) review.close()
    onBusyChanged: {
        if (busy && review.opened)
            review.close();
        const viewport = scroll.contentItem as Flickable;
        if (!busy && viewport && (error || credentials?.notice))
            viewport.contentY = viewport.originY;
    }
    onEntriesChanged: if (review.opened) review.close()

    function account(entry): string {
        const user = entry.domain ? entry.domain + "\\" + entry.user : entry.user;
        const lifetime = entry.lifetime === "session" ? qsTr("Until logout") : qsTr("Permanent");
        return user + "  ·  " + lifetime;
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
    }

    SettingsScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            width: Math.max(0, Math.min(scroll.availableWidth, 900) - 2 * SettingsMetrics.pageInset)
            x: (scroll.availableWidth - width) / 2
            spacing: SettingsMetrics.sectionGap

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: SettingsMetrics.pageTop
                ShellButton {
                    objectName: "credentialsBack"
                    text: qsTr("Back")
                    onClicked: root.backRequested()
                }
                Item { Layout.fillWidth: true }
                ShellButton {
                    objectName: "credentialsRefresh"
                    text: qsTr("Refresh")
                    enabled: !!root.credentials && !root.busy
                    onClicked: root.credentials.refresh()
                }
            }
            Caption {
                text: qsTr("Saved share logins")
                color: ShellTheme.onBackground
                font.pixelSize: SettingsMetrics.titleSize
                font.weight: SettingsMetrics.titleWeight
                Accessible.role: Accessible.Heading
            }
            Caption {
                text: qsTr("Manage network share sign-ins saved by Files in your desktop keyring. Changes apply the next time you sign in. Manage Wi-Fi profiles separately under Network → Saved Wi-Fi networks.")
                color: ShellTheme.onSurfaceMuted
            }
            Caption {
                objectName: "credentialsStatus"
                visible: text.length > 0
                text: root.busy ? qsTr("Accessing the keyring…")
                    : [root.credentials?.notice, root.error].filter(Boolean).join("\n")
                color: root.error && !root.busy ? ShellTheme.error : ShellTheme.onSurface
                Accessible.role: Accessible.AlertMessage
            }
            Caption {
                objectName: "credentialsEmpty"
                visible: !root.busy && !root.error && !root.entries.length
                text: qsTr("No saved credentials. To add one, open Network in Files and choose how long to remember your password when you connect.")
            }
            Repeater {
                model: root.entries
                delegate: Pane {
                    id: entry
                    required property int index
                    required property var modelData
                    readonly property string identity: root.account(modelData)
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    padding: SettingsMetrics.sectionPadding
                    background: SettingsSectionBackground {}

                    contentItem: GridLayout {
                        columns: width >= 600 ? 2 : 1
                        columnSpacing: SettingsMetrics.rowGap
                        rowSpacing: SettingsMetrics.rowGap
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Caption {
                                objectName: "credentialTarget_" + entry.index
                                text: entry.modelData.target
                                font.weight: Font.DemiBold
                            }
                            Caption {
                                objectName: "credentialAccount_" + entry.index
                                text: entry.identity
                                color: ShellTheme.onSurfaceMuted
                            }
                        }
                        RowLayout {
                            enabled: !root.busy
                            ShellButton {
                                objectName: "credentialUpdate_" + entry.index
                                text: qsTr("Update password…")
                                Accessible.name: qsTr("Update password for %1 on %2").arg(entry.identity).arg(entry.modelData.target)
                                onClicked: review.show(entry.modelData, false)
                            }
                            ShellButton {
                                objectName: "credentialForget_" + entry.index
                                text: qsTr("Forget…")
                                Accessible.name: qsTr("Forget %1 on %2").arg(entry.identity).arg(entry.modelData.target)
                                onClicked: review.show(entry.modelData, true)
                            }
                        }
                    }
                }
            }
            Item { Layout.preferredHeight: SettingsMetrics.pageInset }
        }
    }

    SettingsDialog {
        id: review
        objectName: "credentialReview"
        property var entry: null
        property bool forgetting: false
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(480, Math.max(0, (parent?.width ?? 512) - 32))
        height: Math.min(implicitHeight, Math.max(0, (parent?.height ?? 512) - 32))
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        title: forgetting ? qsTr("Forget this sign-in?") : qsTr("Update saved password")

        function show(item, forget) {
            entry = item;
            forgetting = forget;
            open();
        }
        function submit() {
            if (!opened || !apply.enabled)
                return;
            if (forgetting)
                root.credentials.forget(entry.id);
            else
                root.credentials.updatePassword(entry.id, password.text);
            close();
        }

        onOpened: (forgetting ? cancel : password).forceActiveFocus()
        onClosed: {
            password.text = "";
            entry = null;
        }

        contentItem: SettingsScrollView {
            id: form
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: form.availableWidth
                spacing: 10
                Caption {
                    text: review.entry?.target ?? ""
                    font.weight: Font.DemiBold
                }
                Caption {
                    text: review.entry ? root.account(review.entry) : ""
                    color: ShellTheme.onSurfaceMuted
                }
                Caption {
                    text: review.forgetting
                        ? qsTr("This removes the saved password from your keyring. Connected shares stay open.")
                        : qsTr("Enter the current password for this account. This only updates your keyring.")
                }
                ShellTextField {
                    id: password
                    objectName: "credentialPassword"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !review.forgetting
                    echoMode: TextInput.Password
                    passwordMaskDelay: 0
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhHiddenText | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    maximumLength: 4096
                    placeholderText: qsTr("Password")
                    Accessible.name: placeholderText
                    onAccepted: review.submit()
                }
            }
        }
        footer: SettingsDialog.Actions {
            ShellButton {
                id: cancel
                objectName: "credentialCancel"
                text: qsTr("Cancel")
                onClicked: review.close()
            }
            ShellButton {
                id: apply
                objectName: "credentialApply"
                enabled: !!review.entry && !!root.credentials && !root.busy && (review.forgetting || !!password.text)
                text: review.forgetting ? qsTr("Forget") : qsTr("Update")
                highlighted: !review.forgetting
                onClicked: review.submit()
            }
        }
    }
}
