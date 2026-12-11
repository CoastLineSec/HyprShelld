pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Rectangle {
    id: root

    objectName: "emailSidebar"

    required property var profiles
    required property var folders
    property string selectedProfileId: ""
    property string selectedFolderId: ""
    property string manageAccountsObjectName: "emailManageAccounts"
    property bool lifecycleBlocked: false
    signal profileSelected(string profileId)
    signal folderSelected(string profileId, string folderId)
    signal accountsRequested()

    color: ShellTheme.card
    radius: 18
    border.color: ShellTheme.outline
    clip: true

    function profileFolders(profileId) {
        return folders.filter(folder => folder.profileId === profileId);
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: qsTr("Accounts")
                color: ShellTheme.onSurface
                font.pixelSize: 17
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Rectangle {
                visible: root.profiles.length > 0
                implicitWidth: countLabel.implicitWidth + 14
                implicitHeight: 26
                radius: 13
                color: ShellTheme.primaryContainer
                Label {
                    id: countLabel
                    anchors.centerIn: parent
                    text: root.profiles.length
                    color: ShellTheme.primaryContainerForeground
                    font.pixelSize: 11
                }
            }
        }

        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 12

                Repeater {
                    model: root.profiles

                    ColumnLayout {
                        id: profileGroup
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 6

                        ShellButton {
                            id: profileButton
                            objectName: "emailProfile-" + profileGroup.modelData.profileId
                            Layout.fillWidth: true
                            implicitHeight: 54
                            enabled: !root.lifecycleBlocked
                            leftPadding: 8
                            rightPadding: 8
                            Accessible.name: qsTr("Account %1").arg(profileGroup.modelData.accountName)
                            onClicked: root.profileSelected(profileGroup.modelData.profileId)
                            background: Rectangle {
                                radius: ControlMetrics.fieldRadius
                                color: root.selectedProfileId === profileGroup.modelData.profileId
                                    ? ShellTheme.primaryContainer
                                    : profileButton.down ? ShellTheme.surfacePressed
                                    : profileButton.hovered ? ShellTheme.surfaceHover : "transparent"
                                border.width: profileButton.visualFocus ? 2
                                    : ControlMetrics.precise && profileButton.hovered ? 1 : 0
                                border.color: ShellTheme.primary
                            }
                            contentItem: RowLayout {
                                spacing: 10
                                Rectangle {
                                    implicitWidth: 34
                                    implicitHeight: 34
                                    radius: 11
                                    color: profileGroup.modelData.color || ShellTheme.primary
                                    Label {
                                        anchors.centerIn: parent
                                        text: (profileGroup.modelData.accountName || "?").slice(0, 1).toUpperCase()
                                        color: "white"
                                        font.pixelSize: 14
                                        font.weight: Font.Bold
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        text: profileGroup.modelData.accountName || qsTr("Mail account")
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        color: ShellTheme.onSurface
                                        font.weight: Font.Medium
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: profileGroup.modelData.identity || profileGroup.modelData.statusText || ""
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        color: ShellTheme.onSurfaceMuted
                                        font.pixelSize: 11
                                    }
                                }
                                Label {
                                    visible: Number(profileGroup.modelData.unread || 0) > 0
                                    text: profileGroup.modelData.unread
                                    color: ShellTheme.primary
                                    font.weight: Font.DemiBold
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: 12
                            visible: root.selectedProfileId === profileGroup.modelData.profileId
                            spacing: 3

                            Repeater {
                                model: root.profileFolders(profileGroup.modelData.profileId)

                                ShellButton {
                                    id: folderButton
                                    required property var modelData
                                    objectName: "emailFolder-" + modelData.folderId
                                    Layout.fillWidth: true
                                    implicitHeight: 40
                                    enabled: !root.lifecycleBlocked
                                    leftPadding: 12
                                    rightPadding: 12
                                    onClicked: root.folderSelected(modelData.profileId, modelData.folderId)
                                    background: Rectangle {
                                        radius: ControlMetrics.fieldRadius
                                        color: root.selectedFolderId === folderButton.modelData.folderId
                                            ? ShellTheme.surfacePressed
                                            : folderButton.down ? ShellTheme.surfacePressed
                                            : folderButton.hovered ? ShellTheme.surfaceHover : "transparent"
                                        border.width: folderButton.visualFocus ? 2
                                            : ControlMetrics.precise && folderButton.hovered ? 1 : 0
                                        border.color: ShellTheme.primary
                                    }
                                    contentItem: RowLayout {
                                        spacing: 8
                                        Label {
                                            text: folderButton.modelData.role === "inbox" ? "●"
                                                : folderButton.modelData.role === "drafts" ? "✎"
                                                : folderButton.modelData.role === "sent" ? "↗"
                                                : folderButton.modelData.role === "junk" ? "!"
                                                : folderButton.modelData.role === "trash" ? "×" : "○"
                                            color: root.selectedFolderId === folderButton.modelData.folderId
                                                ? ShellTheme.primary : ShellTheme.onSurfaceMuted
                                            Accessible.ignored: true
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: folderButton.modelData.name
                                            textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                            color: ShellTheme.onSurface
                                        }
                                        Label {
                                            visible: Number(folderButton.modelData.unread || 0) > 0
                                            text: folderButton.modelData.unread
                                            color: ShellTheme.onSurfaceMuted
                                            font.pixelSize: 11
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.profiles.length === 0
                    spacing: 10
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("No account is active in Emaild yet.")
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                        color: ShellTheme.onSurfaceMuted
                    }
                    EmailButton {
                        objectName: "emailOpenAccounts"
                        Layout.fillWidth: true
                        text: qsTr("Open Online Accounts")
                        enabled: !root.lifecycleBlocked
                        onClicked: root.accountsRequested()
                    }
                }
            }
        }

        EmailButton {
            objectName: root.manageAccountsObjectName
            Layout.fillWidth: true
            visible: root.profiles.length > 0
            text: qsTr("Manage Online Accounts")
            enabled: !root.lifecycleBlocked
            onClicked: root.accountsRequested()
        }
    }
}
