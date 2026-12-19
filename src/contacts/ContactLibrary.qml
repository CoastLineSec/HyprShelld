pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var view
    required property string query
    readonly property var current: view.sourceCard
    readonly property bool hasCard: !!current && !current.bookKey && !current.deleted && (!view.compact || view.viewing)
    modal: true
    focus: true
    title: qsTr("Organize contacts")
    standardButtons: Dialog.Close
    anchors.centerIn: parent
    width: Math.min(470, view.width - 32)
    height: Math.min(610, view.height - 32)
    onAboutToShow: nameField.clear()

    function run(command) {
        close();
        view.request(command);
    }

    component Section: Label {
        Layout.fillWidth: true
        Layout.topMargin: 6
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }

    component ListRow: ShellItemDelegate {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: 42
    }

    contentItem: ShellScrollView {
        id: scroll
        clip: true
        revealFocus: true
        contentWidth: availableWidth
        stableGutter: true
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 6
            Section {
                visible: dialog.hasCard
                text: dialog.current?.displayName || ""
            }
            ShellButton {
                objectName: "contactsNewLocal"
                visible: !!dialog.view.online
                text: qsTr("New on this device")
                onClicked: {
                    dialog.close();
                    Qt.callLater(() => dialog.view.edit(null));
                }
            }
            ShellButton {
                objectName: "contactsManageBooks"
                visible: !!dialog.view.online
                text: qsTr("Online address books…")
                onClicked: { dialog.close(); dialog.view.openBooks(null); }
            }
            ShellButton {
                visible: !!dialog.view.mailStore
                text: qsTr("Emaild access…")
                onClicked: { dialog.close(); dialog.view.manageEmail(); }
            }
            ShellButton {
                visible: !!dialog.view.exchange && dialog.hasCard
                text: qsTr("Share a vCard…")
                onClicked: {
                    const card = dialog.current;
                    dialog.close();
                    dialog.view.shareCard(card);
                }
            }
            ShellButton {
                visible: dialog.hasCard
                objectName: "contactsSetMyCard"
                text: dialog.current?.id === dialog.view.myCardId ? qsTr("Remove My Card designation") : qsTr("Make My Card")
                onClicked: dialog.run({action: "myCard",
                    id: dialog.current.id === dialog.view.myCardId ? "" : dialog.current.id})
            }
            ShellButton {
                visible: dialog.hasCard
                text: qsTr("Link another card…")
                objectName: "contactsLink"
                onClicked: {
                    dialog.close();
                    dialog.view.beginLink(dialog.current);
                }
            }
            Repeater {
                model: dialog.hasCard ? dialog.view.sources.filter(c => c.id !== dialog.current.id) : []
                ListRow {
                    required property var modelData
                    text: qsTr("Unlink %1").arg(modelData.displayName)
                    onClicked: dialog.run({action: "unlink", id: dialog.current.id, otherId: modelData.id})
                }
            }
            Section { text: qsTr("Lists") }
            Label {
                visible: !dialog.view.lists.length
                Layout.fillWidth: true
                text: qsTr("Add a list name while editing a contact to create a list.")
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
            }
            Repeater {
                model: dialog.view.lists
                ListRow {
                    required property string modelData
                    text: modelData
                    onClicked: { dialog.close(); dialog.view.showList(modelData, false); }
                }
            }
            Section { text: qsTr("Smart lists") }
            Label {
                Layout.fillWidth: true
                text: dialog.query.trim() ? qsTr("Save a search for “%1” across active contacts.").arg(dialog.query)
                    : qsTr("Search for a name, organization or address first to save that search.")
                textFormat: Text.PlainText
                color: ShellTheme.onSurfaceMuted
                wrapMode: Text.Wrap
            }
            RowLayout {
                visible: !!dialog.query.trim()
                Layout.fillWidth: true
                ShellTextField {
                    id: nameField
                    objectName: "contactsSmartListName"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    maximumLength: 64
                    placeholderText: qsTr("New smart list")
                    Accessible.name: placeholderText
                }
                ShellButton {
                    text: qsTr("Save")
                    enabled: !!nameField.text.trim() && !dialog.view.smartLists.some(s => s.name.toLowerCase() === nameField.text.trim().replace(/\s+/g, " ").toLowerCase())
                    onClicked: dialog.run({action: "saveSmartList", name: nameField.text.trim(), query: dialog.query.trim()})
                }
            }
            Repeater {
                model: dialog.view.smartLists
                RowLayout {
                    id: smart
                    required property var modelData
                    Layout.fillWidth: true
                    ListRow {
                        text: smart.modelData.name
                        Accessible.description: smart.modelData.query
                        onClicked: { dialog.close(); dialog.view.showList(smart.modelData.name, true); }
                    }
                    ShellButton {
                        text: qsTr("Remove")
                        Accessible.name: qsTr("Remove saved search %1").arg(smart.modelData.name)
                        onClicked: dialog.run({action: "deleteSmartList", name: smart.modelData.name})
                    }
                }
            }
        }
    }
}
