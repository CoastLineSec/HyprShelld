pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property var card
    signal editRequested()
    signal favoriteRequested()
    signal trashRequested()
    signal restoreRequested()

    spacing: ControlMetrics.panelGap
    onCardChanged: if (scroll.contentItem) (scroll.contentItem as Flickable).contentY = 0

    component Group: ColumnLayout {
        id: group
        required property string heading
        required property var rows
        property bool addresses: false
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        spacing: 7
        visible: rows.length > 0

        Label {
            Layout.fillWidth: true
            text: group.heading
            color: ShellTheme.onSurface
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: values.implicitHeight + 8
            radius: ControlMetrics.menuRadius
            color: ShellTheme.well
            border.width: ControlMetrics.borderWidth
            border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline
            ColumnLayout {
                id: values
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 4
                spacing: 0
                Repeater {
                    model: group.rows
                    ColumnLayout {
                        id: row
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.leftMargin: 10
                        Layout.rightMargin: 10
                        spacing: 4
                        Rectangle {
                            visible: row.index > 0
                            Layout.fillWidth: true
                            implicitHeight: 1
                            color: ShellTheme.outline
                        }
                        Label {
                            visible: !!text
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.topMargin: 5
                            text: row.modelData.label
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: ShellTheme.onSurfaceMuted
                        }
                        TextEdit {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.bottomMargin: 7
                            Layout.topMargin: row.modelData.label ? 0 : 6
                            readOnly: true
                            selectByMouse: true
                            activeFocusOnTab: true
                            text: row.modelData.value
                            textFormat: TextEdit.PlainText
                            wrapMode: TextEdit.Wrap
                            color: ShellTheme.onSurface
                            selectionColor: ShellTheme.primary
                            selectedTextColor: ShellTheme.primaryForeground
                            font.pixelSize: ControlMetrics.precise ? 14 : 15
                            font.family: ShellTheme.fontFamily
                            Accessible.name: row.modelData.label || group.heading
                        }
                        Loader {
                            Layout.fillWidth: true
                            Layout.bottomMargin: 8
                            active: group.addresses
                            visible: active
                            sourceComponent: LocationActions {
                                objectName: "contactLocation" + row.index
                                destination: row.modelData.value
                                localAddress: true
                            }
                        }
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 4
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: root.card?.deleted ? qsTr("Trash") : qsTr("On This Device")
            elide: Text.ElideRight
            color: ShellTheme.onSurfaceMuted
        }
        ShellButton {
            objectName: "contactsFavorite"
            visible: !root.card?.deleted
            implicitWidth: 42
            text: root.card?.favorite ? "★" : "☆"
            font.pixelSize: 21
            Accessible.name: root.card?.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
            ToolTip.text: Accessible.name
            ToolTip.visible: hovered
            ToolTip.delay: 400
            onClicked: root.favoriteRequested()
        }
        ShellButton {
            objectName: "contactsEdit"
            text: qsTr("Edit")
            visible: !root.card?.deleted
            implicitWidth: Math.max(70, implicitContentWidth + 24)
            onClicked: root.editRequested()
        }
        ShellButton {
            objectName: "contactsTrash"
            visible: !root.card?.deleted
            text: qsTr("Delete")
            implicitWidth: Math.max(70, implicitContentWidth + 24)
            onClicked: root.trashRequested()
        }
        ShellButton {
            objectName: "contactsRestore"
            text: qsTr("Restore")
            visible: !!root.card?.deleted
            highlighted: true
            onClicked: root.restoreRequested()
        }
    }

    ShellScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        revealFocus: true
        stableGutter: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            width: scroll.availableWidth
            spacing: ControlMetrics.panelGap + 6

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 8
                Layout.bottomMargin: 8
                spacing: 15
                ContactAvatar {
                    name: root.card?.displayName || ""
                    size: root.width < 430 ? 54 : 74
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.card?.displayName || ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurface
                        font.pixelSize: ControlMetrics.precise ? 21 : 25
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: !!text
                        text: [root.card?.jobTitle, root.card?.company
                            ? [root.card?.firstName, root.card?.lastName].filter(Boolean).join(" ")
                            : root.card?.organization].filter(value => !!value && value !== root.card?.displayName).join(" · ")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurfaceMuted
                    }
                }
            }
            Group { heading: qsTr("Email"); rows: root.card?.emails || [] }
            Group { heading: qsTr("Phone"); rows: root.card?.phones || [] }
            Group { heading: qsTr("Addresses"); addresses: true; rows: root.card?.addresses || [] }
            Group {
                heading: qsTr("Notes")
                rows: root.card?.notes ? [{label: "", value: root.card.notes}] : []
            }
        }
    }
}
