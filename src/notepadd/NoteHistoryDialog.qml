pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var history
    readonly property var diff: history.comparison
    readonly property bool compact: parent.height < 460
    readonly property bool populated: history.entries.length > 0
    readonly property bool different: !!diff.rows?.length
    readonly property var versions: history.entries.map((entry, i, entries) =>
        qsTr("Version %1  ·  %2")
            .arg(entries.length - i).arg(ShellTime.formatDateTime(new Date(entry.savedAt), true)))
    property bool confirming: false

    objectName: "noteHistoryDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(716, parent.width - 24)
    height: Math.min(populated ? 514 : 270, parent.height - 16)
    title: qsTr("Note History")
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    onAboutToShow: {
        confirming = false;
        history.open();
        version.currentIndex = populated ? 0 : -1;
        lines.positionViewAtBeginning();
    }
    onOpened: if (populated) version.forceActiveFocus(); else done.forceActiveFocus()
    onClosed: history.clear()

    function select(index: int) {
        version.currentIndex = index;
        history.select(index);
        lines.positionViewAtBeginning();
    }

    component Explanation: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
    }

    contentItem: ColumnLayout {
        spacing: dialog.compact ? 5 : 10
        RowLayout {
            visible: dialog.populated
            enabled: !dialog.confirming
            Layout.fillWidth: true
            ShellComboBox {
                id: version
                objectName: "historyVersion"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: dialog.versions
                Accessible.name: qsTr("Saved version, newest first")
                onActivated: index => dialog.select(index)
            }
            ShellToolButton {
                objectName: "historyOlder"
                text: qsTr("Older")
                enabled: version.currentIndex + 1 < version.count
                onClicked: dialog.select(version.currentIndex + 1)
            }
            ShellToolButton {
                objectName: "historyNewer"
                text: qsTr("Newer")
                enabled: version.currentIndex > 0
                onClicked: dialog.select(version.currentIndex - 1)
            }
        }

        Explanation {
            objectName: "historyStatus"
            visible: !!text
            Layout.fillHeight: !dialog.different
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
            color: dialog.history.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            text: dialog.history.error || (!dialog.history.settings.enabled
                ? qsTr("Version history is off. Turn it on in Preferences → Note History.")
                : !dialog.populated ? qsTr("No earlier versions yet. Saving a change to the title, text or pictures keeps the previous version here.")
                : !dialog.different ? qsTr("This version matches the current note.") : "")
        }

        RowLayout {
            visible: dialog.different && !dialog.confirming
            spacing: 16
            Label {
                text: qsTr("−  Earlier version")
                color: ShellTheme.error
                font.weight: Font.DemiBold
            }
            Label {
                text: qsTr("+  Current note")
                color: ShellTheme.accentText
                font.weight: Font.DemiBold
            }
            Item { Layout.fillWidth: true }
            Label {
                visible: dialog.width >= 510
                text: qsTr("Lines   −%1   +%2").arg(dialog.diff.removed ?? 0).arg(dialog.diff.added ?? 0)
                color: ShellTheme.onSurfaceMuted
            }
        }
        Explanation {
            visible: !!dialog.diff.limited && !dialog.confirming
            text: qsTr("Large changes are summarized. Restore uses the full version.")
        }
        Rectangle {
            visible: dialog.different
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            color: ShellTheme.well
            radius: ControlMetrics.menuRadius
            border.color: ShellTheme.outline
            ListView {
                id: lines
                objectName: "historyChanges"
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                model: dialog.diff.rows ?? []
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds
                Accessible.name: qsTr("Changes from the earlier version to the current note")
                ScrollBar.vertical: ShellScrollBar { id: scrollBar }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool removed: modelData.kind === "removed"
                    readonly property bool added: modelData.kind === "added"
                    readonly property bool gap: modelData.kind === "gap"
                    readonly property color ink: removed ? ShellTheme.error : added ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
                    objectName: "historyLine" + index
                    width: lines.width - (scrollBar.visible ? scrollBar.width + 4 : 0)
                    height: content.implicitHeight + 12
                    radius: Math.min(6, ControlMetrics.menuRadius)
                    color: removed || added ? Qt.alpha(ink, 0.10) : "transparent"
                    border.color: lines.activeFocus && ListView.isCurrentItem ? ControlMetrics.focusColor : "transparent"
                    RowLayout {
                        id: content
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.margins: 8
                        spacing: 8
                        Label {
                            Layout.preferredWidth: dialog.width < 500 ? 46 : 64
                            horizontalAlignment: Text.AlignRight
                            text: row.gap ? "…" : (row.modelData.before || row.modelData.after || "").toString()
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 12
                        }
                        Label {
                            Layout.preferredWidth: 12
                            text: row.removed ? "−" : row.added ? "+" : ""
                            color: row.ink
                            font.weight: Font.Bold
                        }
                        Label {
                            objectName: "historyText" + row.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: row.modelData.text || qsTr("Blank line")
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            font.italic: row.gap || !row.modelData.text
                            color: row.gap ? ShellTheme.onSurfaceMuted : ShellTheme.onSurface
                        }
                    }
                }
            }
        }

        Explanation {
            visible: dialog.confirming
            color: ShellTheme.onSurface
            text: qsTr("Restore this version? Your current title, text and pictures will be saved in history. Pins, folders and tags stay in place.")
        }
        RowLayout {
            Item { Layout.fillWidth: true }
            ShellButton {
                id: done
                objectName: "closeNoteHistory"
                text: dialog.confirming ? qsTr("Cancel") : qsTr("Done")
                onClicked: {
                    if (dialog.confirming)
                        dialog.confirming = false;
                    else
                        dialog.reject();
                }
            }
            ShellButton {
                objectName: "restoreNoteVersion"
                visible: dialog.different && !dialog.history.error
                text: dialog.confirming ? qsTr("Restore") : qsTr("Restore Version…")
                highlighted: true
                onClicked: {
                    if (!dialog.confirming) {
                        dialog.confirming = true;
                        done.forceActiveFocus();
                    } else if (dialog.history.restore()) {
                        dialog.accept();
                    } else {
                        dialog.confirming = false;
                    }
                }
            }
        }
    }
}
