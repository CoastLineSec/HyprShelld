pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: panel
    required property var transfers
    objectName: "transfersDialog"
    title: qsTr("Transfers")
    width: Math.min(590, parent.width - 24)
    height: Math.min(540, parent.height - 24)
    anchors.centerIn: parent
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function operation(key) {
        switch (key) {
        case "move": return qsTr("Move");
        case "duplicate": return qsTr("Duplicate");
        case "rename": return qsTr("Rename");
        case "link": return qsTr("Create link");
        default: return qsTr("Copy");
        }
    }
    function state(job) {
        switch (job.status) {
        case "queued": return qsTr("Queued");
        case "running": return job.cancelling ? qsTr("Cancelling…") : qsTr("In progress");
        case "conflict": return qsTr("Name already in use");
        case "interrupted": return qsTr("Interrupted. Review both locations before retrying.");
        case "error": return qsTr("Needs attention");
        case "retained": return qsTr("Check both locations");
        case "cancelled": return qsTr("Cancelled");
        case "done": return job.skipped ? qsTr("Finished with skipped items") : qsTr("Complete");
        default: return "";
        }
    }
    function details(item) {
        if (!item?.path)
            return "";
        const kind = item.link ? qsTr("Link") : item.folder ? qsTr("Folder") : Qt.locale().formattedDataSize(item.size);
        return kind + "  ·  " + ShellTime.formatDateTime(new Date(item.modified));
    }

    component Line: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        wrapMode: Text.Wrap
        font.pixelSize: 13
    }

    contentItem: ColumnLayout {
        spacing: 10
        Line {
            visible: !!text
            color: ShellTheme.error
            text: panel.transfers.error
        }
        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            stableGutter: true
            revealFocus: true
            clip: true
            ColumnLayout {
                width: scroll.availableWidth
                spacing: 10
                Line {
                    visible: !panel.transfers.jobs.length
                    text: qsTr("No transfers")
                    horizontalAlignment: Text.AlignHCenter
                }
                Repeater {
                    model: panel.transfers.jobs.length
                    delegate: Rectangle {
                        id: card
                        required property int index
                        readonly property var job: panel.transfers.jobs[index] ?? ({})
                        readonly property bool conflict: job.status === "conflict"
                        readonly property bool review: job.status === "interrupted" || job.status === "error"
                        readonly property bool finished: ["retained", "done", "cancelled"].includes(job.status)
                        readonly property string current: [job.id, job.source, job.status, job.existing?.identity].join("|")
                        property bool confirming: false
                        onCurrentChanged: {
                            confirming = false;
                            remaining.checked = false;
                        }
                        Layout.fillWidth: true
                        implicitHeight: body.implicitHeight + 24
                        radius: ControlMetrics.menuRadius
                        color: ShellTheme.canvas
                        border.color: ControlMetrics.highContrast ? ShellTheme.outlineStrong : ShellTheme.outline
                        border.width: ControlMetrics.borderWidth

                        ColumnLayout {
                            id: body
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 12
                            spacing: 7
                            Line {
                                color: ShellTheme.onSurface
                                font.weight: Font.DemiBold
                                font.pixelSize: 15
                                text: panel.operation(card.job.operation) + "  ·  " + (card.job.name || "")
                            }
                            Line {
                                objectName: "jobState-" + card.index
                                text: panel.state(card.job)
                                font.weight: Font.Medium
                                color: card.conflict || card.review || card.job.status === "retained"
                                    ? ShellTheme.warning : ShellTheme.accentText
                            }
                            Line {
                                text: qsTr("From %1").arg(card.job.source || "")
                                wrapMode: Text.WrapAnywhere
                            }
                            Line {
                                visible: card.conflict
                                text: panel.details(card.job.incoming)
                            }
                            Line {
                                text: card.job.output && card.finished ? qsTr("Saved as %1").arg(card.job.output)
                                    : qsTr("To %1").arg(card.job.destination || "")
                                wrapMode: Text.WrapAnywhere
                            }
                            Line {
                                visible: card.conflict
                                text: qsTr("Existing item · %1").arg(panel.details(card.job.existing))
                            }
                            Rectangle {
                                visible: card.job.status === "running"
                                Layout.fillWidth: true
                                Layout.preferredHeight: ControlMetrics.railHeight
                                radius: height / 2
                                color: ShellTheme.track
                                Rectangle {
                                    height: parent.height
                                    radius: height / 2
                                    width: parent.width * Math.max(0, Math.min(1, card.job.progress || 0))
                                    color: ShellTheme.primary
                                }
                            }
                            Line {
                                text: qsTr("%1 of %2 finished").arg(card.job.completed ?? 0).arg(card.job.total ?? 0)
                                    + (card.job.skipped ? qsTr(" · %1 skipped").arg(card.job.skipped) : "")
                                    + (card.job.status === "running" ? " · " + Math.floor(100 * (card.job.progress || 0)) + "%" : "")
                            }
                            Line {
                                visible: !!text && !card.conflict
                                text: card.job.message || ""
                                color: ShellTheme.onSurface
                            }
                            ShellCheckBox {
                                id: remaining
                                visible: card.conflict && card.job.total - card.job.completed > 1
                                text: qsTr("Apply to remaining conflicts")
                                enabled: !card.confirming
                            }
                            Line {
                                visible: card.confirming
                                text: remaining.checked ? qsTr("Replace this file and remaining conflicting files in this transfer? This cannot be undone.")
                                    : qsTr("Replace the existing file? This cannot be undone.")
                                color: ShellTheme.error
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 5
                                ShellButton {
                                    objectName: "jobKeep-" + card.index
                                    visible: card.conflict && !card.confirming
                                    text: qsTr("Keep both")
                                    highlighted: true
                                    onClicked: panel.transfers.resolve(card.job.id, "keep", remaining.checked)
                                }
                                ShellButton {
                                    objectName: "jobSkip-" + card.index
                                    visible: card.conflict && !card.confirming
                                    text: qsTr("Skip")
                                    onClicked: panel.transfers.resolve(card.job.id, "skip", remaining.checked)
                                }
                                ShellButton {
                                    objectName: "jobReplace-" + card.index
                                    visible: card.conflict && !!card.job.canReplace
                                    text: card.confirming ? qsTr("Replace now") : qsTr("Replace…")
                                    onClicked: {
                                        if (card.confirming)
                                            panel.transfers.resolve(card.job.id, "replace", remaining.checked);
                                        else
                                            card.confirming = true;
                                    }
                                }
                                ShellButton {
                                    visible: card.confirming
                                    text: qsTr("Go back")
                                    onClicked: card.confirming = false
                                }
                                ShellButton {
                                    objectName: "jobRetry-" + card.index
                                    visible: card.review
                                    text: qsTr("Retry")
                                    onClicked: panel.transfers.retry(card.job.id)
                                }
                                ShellButton {
                                    objectName: "jobCancel-" + card.index
                                    visible: !card.finished && !card.confirming
                                    enabled: !card.job.cancelling
                                    text: qsTr("Cancel")
                                    onClicked: panel.transfers.cancel(card.job.id)
                                }
                                ShellButton {
                                    objectName: "jobDismiss-" + card.index
                                    visible: card.finished
                                    text: qsTr("Dismiss")
                                    onClicked: panel.transfers.dismiss(card.job.id)
                                }
                            }
                        }
                    }
                }
            }
        }
        ShellButton {
            objectName: "closeTransfers"
            Layout.alignment: Qt.AlignRight
            text: qsTr("Close")
            onClicked: panel.close()
        }
    }
}
