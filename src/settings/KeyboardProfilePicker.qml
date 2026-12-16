pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsDialog {
    id: root

    required property var choices
    required property string status
    required property bool canRefresh
    signal refreshRequested()
    signal selected(var choice)

    objectName: "keyboardProfilePicker"
    title: qsTr("Keyboard profiles")
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    width: Math.min(590, parent ? parent.width - 16 : 590)
    height: Math.min(implicitHeight, parent ? parent.height - 16 : implicitHeight)
    padding: 16
    onAboutToShow: if (canRefresh) refreshRequested()
    onOpened: if (list.visible) list.forceActiveFocus(Qt.TabFocusReason)

    contentItem: ColumnLayout {
        spacing: 10

        Label {
            objectName: "keyboardPickerStatus"
            Layout.fillWidth: true
            text: root.status
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
        }

        ListView {
            id: list

            function chooseCurrent() {
                if (root.choices[currentIndex]?.enabled)
                    root.selected(root.choices[currentIndex]);
            }

            objectName: "keyboardProfileList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(contentHeight, 420)
            visible: count > 0
            activeFocusOnTab: true
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            highlightMoveVelocity: -1
            Keys.onReturnPressed: chooseCurrent()
            Keys.onEnterPressed: chooseCurrent()
            Keys.onSpacePressed: chooseCurrent()
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                    list.currentIndex = event.key === Qt.Key_Home ? 0 : list.count - 1;
                    event.accepted = true;
                }
            }
            clip: true
            model: root.choices
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: SettingsScrollBar {}
            delegate: ColumnLayout {
                id: entry

                required property var modelData
                required property int index
                width: list.width - 10
                spacing: 2

                Label {
                    visible: text.length > 0
                    Layout.topMargin: 6
                    Layout.fillWidth: true
                    text: entry.modelData.heading
                    color: ShellTheme.primary
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }

                ShellItemDelegate {
                    objectName: entry.modelData.key
                    Layout.fillWidth: true
                    Layout.minimumHeight: 56
                    selectedOption: list.activeFocus && list.currentIndex === entry.index
                    focusPolicy: Qt.NoFocus
                    enabled: entry.modelData.enabled
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("%1 · %2 · %3").arg(entry.modelData.selector)
                        .arg(entry.modelData.detail).arg(entry.modelData.action)
                    onClicked: root.selected(entry.modelData)
                    contentItem: RowLayout {
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 3
                            Label {
                                Layout.fillWidth: true
                                text: entry.modelData.selector
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                                color: ShellTheme.onSurface
                                font.weight: Font.Medium
                            }
                            Label {
                                Layout.fillWidth: true
                                text: entry.modelData.detail
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                            }
                        }

                        Label {
                            text: entry.modelData.action
                            color: enabled ? ShellTheme.primary : ShellTheme.onSurfaceMuted
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Hyprland assigns device names when keyboards connect. Check numbered names if you reconnect identical keyboards.")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            wrapMode: Text.Wrap
        }
    }

    footer: RowLayout {
        spacing: 8
        ShellButton {
            objectName: "refreshKeyboardProfilesButton"
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.bottomMargin: 14
            implicitHeight: 44
            text: qsTr("Refresh")
            icon.name: "view-refresh-symbolic"
            enabled: root.canRefresh
            onClicked: root.refreshRequested()
        }
        ShellButton {
            objectName: "cancelKeyboardPickerButton"
            Layout.fillWidth: true
            Layout.rightMargin: 16
            Layout.bottomMargin: 14
            implicitHeight: 44
            text: qsTr("Cancel")
            onClicked: root.reject()
        }
    }
}
