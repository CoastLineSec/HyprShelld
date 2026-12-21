pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var history
    readonly property var saved: history.settings
    property bool confirming: false
    readonly property bool reducing: saved.enabled && (!automatic.checked || days.value < saved.days
        || versions.value < saved.count || storage.value < saved.mib)

    objectName: "historyOptions"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(458, parent.width - 24)
    height: Math.min(implicitHeight, parent.height - 16)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("Note History")
    onAboutToShow: {
        confirming = false;
        history.loadSettings();
        automatic.checked = saved.enabled;
        days.value = saved.days;
        versions.value = saved.count;
        storage.value = saved.mib;
    }

    component Explanation: Label {
        color: ShellTheme.onSurfaceMuted
        textFormat: Text.PlainText
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
    }

    contentItem: ColumnLayout {
        spacing: 10
        ShellScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            implicitHeight: options.implicitHeight
            visible: !dialog.confirming && dialog.saved.available
            clip: true
            revealFocus: true
            stableGutter: true
            contentWidth: availableWidth
            ColumnLayout {
                id: options
                width: parent.width - 12
                spacing: 8
                ShellSwitch {
                    id: automatic
                    objectName: "automaticHistory"
                    Layout.fillWidth: true
                    text: qsTr("Keep previous versions")
                }
                Explanation {
                    text: qsTr("Saves earlier titles, text and pictures for notes under On This Computer. Oldest versions are removed first.")
                }
                RowLayout {
                    enabled: automatic.checked
                    Label { Layout.fillWidth: true; text: qsTr("Keep for (days)"); color: ShellTheme.onSurface }
                    ShellSpinBox {
                        id: days
                        objectName: "historyDays"
                        from: 1
                        to: 365
                        editable: true
                        Accessible.name: qsTr("Days to keep versions")
                    }
                }
                RowLayout {
                    enabled: automatic.checked
                    Label { Layout.fillWidth: true; text: qsTr("Versions per note"); color: ShellTheme.onSurface }
                    ShellSpinBox {
                        id: versions
                        objectName: "historyCount"
                        from: 1
                        to: 500
                        editable: true
                        Accessible.name: qsTr("Versions per note")
                    }
                }
                RowLayout {
                    enabled: automatic.checked
                    Label { Layout.fillWidth: true; text: qsTr("All history (MiB)"); color: ShellTheme.onSurface }
                    ShellSpinBox {
                        id: storage
                        objectName: "historyStorage"
                        from: 64
                        to: 2048
                        editable: true
                        Accessible.name: qsTr("History storage limit in MiB")
                    }
                }
                Explanation {
                    objectName: "historyUsage"
                    text: qsTr("History uses %1. Current notes and backups are separate.")
                        .arg(Qt.locale().formattedDataSize(dialog.saved.bytes))
                }
            }
        }
        Explanation {
            objectName: "historyWarning"
            visible: dialog.confirming
            color: ShellTheme.onSurface
            text: automatic.checked
                ? qsTr("Apply shorter limits now? Older versions beyond the new limits will be permanently deleted. Current notes stay unchanged.")
                : qsTr("Turn off history and permanently delete all previous versions? Current notes stay unchanged.")
        }
        Explanation {
            visible: !!text
            text: dialog.history.error
            color: ShellTheme.error
        }
        RowLayout {
            ShellToolButton {
                objectName: "historyDefaults"
                visible: !dialog.confirming && dialog.saved.available
                text: qsTr("Defaults")
                onClicked: {
                    automatic.checked = true;
                    days.value = 30;
                    versions.value = 100;
                    storage.value = 128;
                }
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                id: cancel
                objectName: "cancelHistoryOptions"
                text: qsTr("Cancel")
                onClicked: {
                    if (dialog.confirming)
                        dialog.confirming = false;
                    else
                        dialog.reject();
                }
            }
            ShellButton {
                objectName: "applyHistoryOptions"
                visible: dialog.saved.available
                text: dialog.confirming ? (automatic.checked ? qsTr("Apply Limits") : qsTr("Delete History"))
                    : dialog.reducing ? qsTr("Review…") : qsTr("Apply")
                highlighted: !dialog.confirming
                onClicked: {
                    if (!dialog.confirming && dialog.reducing) {
                        dialog.confirming = true;
                        cancel.forceActiveFocus();
                    } else if (dialog.history.configure(automatic.checked, days.value, storage.value, versions.value)) {
                        dialog.accept();
                    } else {
                        dialog.confirming = false;
                    }
                }
            }
        }
    }
}
