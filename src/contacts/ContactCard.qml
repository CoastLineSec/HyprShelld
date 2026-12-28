pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property var card
    property bool combined: false
    property bool online: false

    function formatValue(row) {
        if (!["birthday", "anniversary", "otherDate"].includes(row.type))
            return row.value;
        const date = /^(\d{4}|-)-(\d{2})-(\d{2})$/.exec(row.value);
        if (!date)
            return row.value;
        const parsed = new Date(2000, Number(date[2]) - 1, Number(date[3]));
        if (date[1] !== "-")
            parsed.setFullYear(Number(date[1]));
        return date[1] === "-" ? Qt.formatDate(parsed, "MMMM d")
            : parsed.toLocaleDateString(Qt.locale(), Locale.LongFormat);
    }

    readonly property color accent: ShellTheme.appAccent("Contactsd")
    readonly property string email: card?.emails?.[0]?.value || ""
    readonly property string phone: String(card?.phones?.[0]?.value || "").replace(/[ ().-]/g, "")
    readonly property bool callable: /^\+?[0-9]{3,20}$/.test(phone)

    function launch(scheme, address) {
        const target = scheme === "mailto:" ? encodeURIComponent(address).replace("%40", "@") : address;
        handlerError.visible = !Qt.openUrlExternally(scheme + target);
    }

    signal favoriteRequested()
    signal trashRequested()
    signal restoreRequested()

    spacing: ControlMetrics.panelGap
    onCardChanged: {
        revealPrivate.checked = false;
        handlerError.visible = false;
        if (scroll.contentItem)
            (scroll.contentItem as Flickable).contentY = 0;
    }
    onVisibleChanged: if (!visible) revealPrivate.checked = false

    component ContactAction: ShellAction {
        id: action

        implicitHeight: 35
        implicitWidth: contentItem.implicitWidth + (root.width < 380 ? 16 : 32)
        background: Rectangle {
            radius: ControlMetrics.structured ? 4 : 9
            color: action.down ? ShellTheme.surfacePressed : action.hovered ? ShellTheme.surfaceHover
                : action.highlightedAction ? ShellTheme.selection(action.accent) : ShellTheme.soft
            border.width: action.visualFocus ? ControlMetrics.focusWidth : action.highlightedAction ? 0 : 1
            border.color: action.visualFocus ? ControlMetrics.focusColor
                : ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.divider
        }
    }

    component Divider: Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.divider
    }

    component Group: ColumnLayout {
        id: group

        required property string heading
        required property var rows
        property string glyph: "list"
        property bool addresses: false
        property bool email: false
        property bool preferredFirst: false

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        spacing: 0
        visible: rows.length > 0

        Repeater {
            model: group.rows
            ColumnLayout {
                id: row

                required property var modelData
                required property int index
                property bool expanded: false
                readonly property string label: modelData.label || modelData.type || group.heading
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    Layout.minimumHeight: ControlMetrics.precise ? 46 : 53
                    spacing: root.width < 390 ? 7 : 14
                    ShellGlyph {
                        name: row.modelData.type === "birthday" ? "cake" : group.glyph
                        color: ShellTheme.onSurfaceMuted
                        size: 16
                    }
                    Label {
                        Layout.preferredWidth: Math.min(102, root.width * 0.24)
                        Layout.minimumWidth: 0
                        text: group.preferredFirst && row.index === 0 && group.rows.length > 1
                            ? qsTr("%1 · Preferred").arg(row.label) : row.label
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurfaceMuted
                    }
                    TextEdit {
                        id: value
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.topMargin: 8
                        Layout.bottomMargin: 8
                        readOnly: true
                        selectByMouse: true
                        activeFocusOnTab: true
                        text: root.formatValue(row.modelData)
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                        color: ShellTheme.onSurface
                        selectionColor: ShellTheme.primary
                        selectedTextColor: ShellTheme.primaryForeground
                        font.pixelSize: 14
                        font.family: ShellTheme.fontFamily
                        Accessible.name: row.label
                    }
                    ShellAction {
                        visible: group.email && group.rows.length > 1 && !root.card?.deleted
                        glyph: "mail"
                        hint: qsTr("Write email to %1").arg(row.modelData.value)
                        onClicked: root.launch("mailto:", row.modelData.value)
                    }
                    ShellAction {
                        glyph: group.addresses ? (row.expanded ? "chevron-down" : "chevron-right")
                            : copied.running ? "check" : "copy"
                        hint: group.addresses ? qsTr("Map and directions") : qsTr("Copy %1").arg(row.label)
                        onClicked: {
                            if (group.addresses) {
                                row.expanded = !row.expanded;
                                return;
                            }
                            value.selectAll();
                            value.copy();
                            value.deselect();
                            copied.restart();
                        }
                        Timer { id: copied; interval: 1500 }
                    }
                }
                Loader {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.bottomMargin: 8
                    active: group.addresses && row.expanded
                    visible: active
                    sourceComponent: LocationActions {
                        objectName: "contactLocation" + row.index
                        destination: row.modelData.value
                        localAddress: !root.online
                    }
                }
                Divider {}
            }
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
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: 22
                spacing: 19
                ContactAvatar {
                    name: root.card?.displayName || ""
                    cardPhoto: root.card?.photo || ""
                    size: root.width < 430 ? 54 : 80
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
                        font.pixelSize: ControlMetrics.precise ? 21 : 27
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
                RowLayout {
                    visible: !root.combined
                    Layout.alignment: Qt.AlignTop
                    spacing: 3
                    ShellAction {
                        objectName: "contactsFavorite"
                        visible: !root.card?.deleted
                        glyph: "star"
                        hint: root.card?.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                        onClicked: root.favoriteRequested()
                        contentItem: ShellGlyph {
                            name: "star"
                            color: root.card?.favorite ? ShellTheme.warning : ShellTheme.onSurfaceMuted
                            size: 19
                        }
                    }
                    ShellAction {
                        objectName: "contactsRestore"
                        visible: !!root.card?.deleted
                        text: qsTr("Restore")
                        glyph: "rotate-ccw"
                        accent: root.accent
                        onClicked: root.restoreRequested()
                    }
                    ShellAction {
                        visible: !root.card?.deleted
                        glyph: "ellipsis"
                        hint: qsTr("More contact actions")
                        onClicked: actions.popup()
                        Menu {
                            id: actions
                            MenuItem {
                                objectName: "contactsTrash"
                                text: qsTr("Delete contact…")
                                onTriggered: root.trashRequested()
                            }
                        }
                    }
                }
            }
            RowLayout {
                visible: !root.card?.deleted && (!!root.email || root.callable)
                Layout.fillWidth: true
                Layout.bottomMargin: 25
                spacing: 9
                ContactAction {
                    visible: !!root.email
                    text: qsTr("Email")
                    accent: root.accent
                    glyph: "mail"
                    onClicked: root.launch("mailto:", root.email)
                }
                ContactAction {
                    visible: root.callable
                    text: qsTr("Call")
                    glyph: "phone"
                    onClicked: root.launch("tel:", root.phone)
                }
                ContactAction {
                    visible: root.callable
                    text: qsTr("Message")
                    glyph: "message-circle"
                    onClicked: root.launch("sms:", root.phone)
                }
                Item { Layout.fillWidth: true }
            }
            Label {
                id: handlerError
                visible: false
                Layout.fillWidth: true
                Layout.bottomMargin: 8
                wrapMode: Text.Wrap
                text: qsTr("Check your default application or copy the address or number.")
                color: ShellTheme.error
            }
            Divider {}
            Group { heading: qsTr("Phone"); glyph: "phone"; preferredFirst: true; rows: root.card?.phones || [] }
            Group { heading: qsTr("Email"); glyph: "mail"; email: true; preferredFirst: true; rows: root.card?.emails || [] }
            Group { heading: qsTr("Addresses"); glyph: "map-pin"; preferredFirst: true; addresses: true; rows: root.card?.addresses || [] }
            Group { heading: qsTr("Details"); rows: root.card?.details || [] }
            Group {
                heading: qsTr("Lists")
                rows: root.card?.lists?.length ? [{label: "", value: root.card.lists.join(" · ")}] : []
            }
            Group {
                heading: qsTr("Notes")
                rows: root.card?.notes ? [{label: "", value: root.card.notes}] : []
            }
            ShellButton {
                id: revealPrivate
                Layout.topMargin: 16
                objectName: "contactRevealPrivate"
                visible: !root.combined && !!root.card?.privateNote
                checkable: true
                text: checked ? qsTr("Hide private note") : qsTr("Show private note")
            }
            Group {
                heading: qsTr("Private note · On this device")
                rows: revealPrivate.checked && root.card?.privateNote
                    ? [{label: "", value: root.card.privateNote}] : []
            }
        }
    }
}
