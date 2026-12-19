pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root
    objectName: "onlinePreferencesDialog"

    required property var online
    required property bool blocked
    property var book: null
    property bool saving: false
    property string error: ""
    readonly property bool canWrite: !!(book?.serverWritable ?? book?.writable)
    readonly property bool scheduled: interval.currentIndex > 0
    readonly property var minutes: [0, 15, 30, 60, 180, 360, 720, 1440]
    signal saved()

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(500, parent ? parent.width - 32 : 500)
    height: Math.min(590, parent ? parent.height - 32 : 590)
    modal: true
    focus: true
    title: qsTr("Address book settings")
    closePolicy: saving ? Popup.NoAutoClose : Popup.CloseOnEscape
    onOpened: interval.forceActiveFocus(Qt.TabFocusReason)

    function show(entry, isDefault) {
        book = entry;
        error = "";
        interval.currentIndex = Math.max(0, minutes.indexOf(entry.intervalMinutes));
        metered.checked = !!entry.allowMetered;
        battery.checked = !!entry.allowBattery;
        download.checked = !!entry.downloadOnly;
        makeDefault.checked = canWrite && !download.checked && isDefault;
        if (scroll.contentItem)
            (scroll.contentItem as Flickable).contentY = 0;
        open();
    }

    function apply() {
        if (!book || saving || blocked || online.busy || interval.currentIndex < 0)
            return;
        saving = true;
        error = "";
        if (online.request({action: "preferencesOnline", key: book.key,
                intervalMinutes: minutes[interval.currentIndex], allowMetered: metered.checked,
                allowBattery: battery.checked, downloadOnly: download.checked,
                makeDefault: makeDefault.checked}) === false) {
            saving = false;
            error = qsTr("Another operation is in progress. Try again.");
        }
    }

    Connections {
        target: root.online
        function onFinished(reply) {
            if (!root.saving)
                return;
            root.saving = false;
            if (!reply.ok) {
                root.error = reply.error || qsTr("Could not save address book settings.");
                return;
            }
            root.close();
            root.saved();
        }
    }

    component Note: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
    }
    component Toggle: ShellCheckBox {
        id: control
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        contentItem: Note {
            leftPadding: control.indicator.width + control.spacing
            text: control.text
            color: control.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
        }
    }
    contentItem: ColumnLayout {
        spacing: 10
        Note {
            visible: !!root.error
            objectName: "onlinePreferencesError"
            text: root.error
            color: ShellTheme.error
            Accessible.role: Accessible.StatusBar
        }
        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            enabled: !root.saving && !root.blocked
            clip: true
            revealFocus: true
            stableGutter: true
            contentWidth: availableWidth
            ColumnLayout {
                width: scroll.availableWidth
                spacing: 9
                Note {
                    text: root.book ? [root.book.accountLabel, root.book.label].join(" · ") : ""
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    Accessible.role: Accessible.Heading
                }
                Note { text: qsTr("Sync frequency") }
                ShellComboBox {
                    id: interval
                    objectName: "onlineInterval"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    implicitHeight: 42
                    Accessible.name: qsTr("Sync frequency")
                    model: [qsTr("Manual"), qsTr("Every 15 minutes"), qsTr("Every 30 minutes"), qsTr("Every hour"),
                            qsTr("Every 3 hours"), qsTr("Every 6 hours"), qsTr("Every 12 hours"), qsTr("Every day")]
                }
                Note {
                    visible: root.scheduled
                    text: root.book?.lastSync
                        ? qsTr("Background sync pauses when a transfer needs review.")
                        : qsTr("Choose Sync now once to start the schedule. The first sync must succeed.")
                }
                Toggle {
                    id: metered
                    objectName: "onlineAllowMetered"
                    visible: root.scheduled
                    text: qsTr("Allow metered or unknown networks")
                }
                Toggle {
                    id: battery
                    objectName: "onlineAllowBattery"
                    visible: root.scheduled
                    text: qsTr("Allow battery power or unknown power status")
                }
                Toggle {
                    id: download
                    objectName: "onlineDownloadOnly"
                    visible: root.canWrite
                    text: qsTr("Download only")
                    onToggled: if (checked) makeDefault.checked = false
                }
                Note {
                    text: !root.canWrite ? qsTr("The provider allows read-only access.")
                        : download.checked ? qsTr("Editing is disabled. Pending changes stay on this device until uploads are enabled again.")
                        : root.scheduled ? qsTr("Background sync can upload pending edits and deletions.")
                        : qsTr("Sync now can upload pending edits and deletions.")
                }
                Toggle {
                    id: makeDefault
                    objectName: "onlineMakeDefault"
                    visible: root.canWrite
                    enabled: !download.checked
                    text: qsTr("Default for new contacts")
                }
                Note {
                    visible: makeDefault.checked
                    text: qsTr("New contact opens this book. You can still create a local contact from Organize.")
                }
            }
        }
    }
    footer: RowLayout {
        Item { Layout.fillWidth: true }
        ShellButton {
            objectName: "onlinePreferencesCancel"
            Layout.margins: 10
            enabled: !root.saving
            text: qsTr("Cancel")
            onClicked: root.close()
        }
        ShellButton {
            objectName: "onlinePreferencesApply"
            Layout.margins: 10
            text: root.saving ? qsTr("Saving…") : qsTr("Save")
            enabled: !root.saving && !root.blocked && !root.online?.busy
            highlighted: true
            onClicked: root.apply()
        }
    }
}
