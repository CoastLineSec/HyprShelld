pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root

    property var contactBook: null
    required property var mail
    property bool reviewingReply: false
    signal calendarReplyRequested(string fileId, string decision, var content)
    property string previewSource: ""
    // Retain only the last explicitly previewed, locally decoded image while
    // both the current message and its temporary attachment copy are present.
    property var thumbnail: null
    onCurrentSourceChanged: thumbnail = null
    onCopiesChanged: if (thumbnail && !copies.some(file => file.id === thumbnail.id)) thumbnail = null
    readonly property string currentSource: JSON.stringify([mail.reading?.sourceScope, mail.reading?.messageId])
    readonly property var store: mail.receivedStore
    readonly property var files: Array.from(mail.reading?.attachments || [])
    readonly property var copies: Array.from(store.items)
    readonly property var transfer: mail.transfer || ({})
    readonly property bool downloading: transfer.state === "downloading"
    readonly property bool batch: downloading && transfer.all === true
    readonly property bool modal: viewer.visible || exporter.busy || confirm.visible
    readonly property bool truncated: !!mail.reading?.moreAttachments
    readonly property int missing: files.length - copies.length
    // A wire size can include base64 overhead. Only the decoded bytes count
    // toward the limit, which the client enforces again during the transfer.
    readonly property bool overBudget: (transfer.all && transfer.state === "limit")
        || store.totalBytes + files.reduce((sum, file) => sum + (!file.downloadable || file.encodedSize
            || copies.some(copy => copy.id === file.id) ? 0 : file.size), 0) > store.totalLimit
    readonly property bool canSaveAll: !truncated && !overBudget && files.every(file => file.downloadable)
    readonly property bool narrow: width < 390
    property Item lastAction
    property bool savingBatch: false

    objectName: "emailReceivedAttachments"
    implicitHeight: rows.implicitHeight

    function typeLabel(mimeType) {
        switch (mimeType) {
        case "application/pdf": return "PDF";
        case "image/png": return "PNG";
        case "image/jpeg": return "JPEG";
        case "image/webp": return "WebP";
        case "text/plain": return qsTr("Plain text");
        case "text/calendar": return qsTr("Calendar");
        case "text/vcard": case "text/x-vcard": case "application/vcard": case "application/x-vcard":
            return qsTr("Contact card");
        case "application/octet-stream": return qsTr("File");
        default: return mimeType || qsTr("File");
        }
    }

    function restoreFocus() {
        if (visible && !modal && lastAction?.visible && lastAction.enabled)
            lastAction.forceActiveFocus(Qt.TabFocusReason);
    }
    onTransferChanged: {
        if (!savingBatch || transfer.state === "downloading")
            return;
        savingBatch = false;
        if (transfer.all && transfer.state === "ready" && missing === 0 && canSaveAll)
            exporter.saveAll();
    }
    Component.onDestruction: {
        if (modal) {
            exporter.cancel();
            viewer.close();
            confirm.close();
        }
    }

    component Action: EmailButton {
        implicitHeight: ControlMetrics.precise ? 32 : 36
        implicitWidth: contentItem.implicitWidth + horizontalPadding * 2 + 2
        horizontalPadding: ControlMetrics.fluid ? 13 : 10
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
    }

    component Detail: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 12
        wrapMode: Text.Wrap
        visible: !!text
    }

    ColumnLayout {
        id: rows
        anchors.fill: parent
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 7
            visible: root.files.length > 1 || root.truncated || root.batch
            EmailIcon { name: "attachment"; color: ShellTheme.appAccent("Emaild") }
            Detail {
                text: root.batch ? qsTr("Downloading %1 of %2").arg(root.transfer.index).arg(root.transfer.total)
                    : root.truncated ? qsTr("Attachments (%1+)").arg(root.files.length)
                    : qsTr("Attachments (%1)").arg(root.files.length)
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                font.pixelSize: 14
                Accessible.role: Accessible.Heading
            }
            Action {
                id: saveAll
                objectName: "emailReceivedSaveAll"
                text: root.batch ? qsTr("Cancel") : root.canSaveAll ? qsTr("Save all…") : qsTr("Save downloaded…")
                visible: root.files.length > 1 && (root.canSaveAll || root.copies.length > 0)
                enabled: !root.modal && (!root.downloading || root.batch)
                onClicked: {
                    if (root.batch) {
                        root.mail.cancelAttachment();
                        return;
                    }
                    root.lastAction = saveAll;
                    if (root.canSaveAll && root.missing > 0)
                        confirm.open();
                    else
                        exporter.saveAll();
                }
            }
        }

        Detail {
            objectName: "emailReceivedLimits"
            text: root.truncated ? qsTr("Only the first %1 attachments are shown.").arg(root.store.fileLimit)
                : root.overBudget ? qsTr("Download files individually. Remove local copies to stay within %1.")
                    .arg(Qt.locale().formattedDataSize(root.store.totalLimit, 0)) : ""
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !!exporter.status || (!!root.copies.length && !root.downloading)
            Detail {
                objectName: "emailReceivedSaveStatus"
                text: exporter.status || (root.copies.length && !root.downloading
                    ? qsTr("Save a copy to keep it after leaving this message.") : "")
                color: exporter.failed ? ShellTheme.error : exporter.status ? ShellTheme.appAccent("Emaild") : ShellTheme.onSurfaceMuted
            }
            Action {
                objectName: "emailReceivedShowInFolder"
                text: qsTr("Show in Folder")
                visible: !!root.store?.canShowInFolder
                enabled: !root.modal && !root.downloading
                onClicked: root.store.showInFolder()
            }
        }

        Repeater {
            // Preserve keyboard focus as the client publishes progress and individual copies.
            model: root.files.length
            delegate: Rectangle {
                id: entry

                required property int index
                readonly property var file: root.files[index] || ({})
                readonly property var copy: root.copies.find(item => item.id === file.id)
                readonly property string downloadState: root.transfer.id === file.id ? root.transfer.state || "" : ""
                readonly property bool fetching: downloadState === "downloading"
                readonly property bool retry: ["cancelled", "failed", "limit"].includes(downloadState)
                readonly property string size: !file.downloadable && !file.size ? qsTr("Size unknown")
                    : Qt.locale().formattedDataSize(copy ? copy.size : file.size || 0, 1)

                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: contents.implicitHeight + 2 * contents.anchors.margins + photo.height
                radius: ControlMetrics.fieldRadius
                color: ShellTheme.soft
                border.color: ShellTheme.divider
                border.width: 1
                Image {
                    id: photo
                    objectName: "emailReceivedImage-" + entry.index
                    width: parent.width
                    height: visible ? Math.min(168, width * 0.215) : 0
                    visible: !!entry.copy && root.thumbnail?.id === entry.file.id
                    source: visible ? root.thumbnail.image : ""
                    cache: false
                    fillMode: Image.PreserveAspectCrop
                    clip: true
                    Accessible.name: entry.file.name || ""
                    TapHandler {
                        enabled: preview.enabled
                        onTapped: preview.click()
                    }
                }

                ColumnLayout {
                    id: contents
                    anchors.fill: parent
                    anchors.margins: ControlMetrics.precise ? 5 : 6
                    anchors.topMargin: anchors.margins + photo.height
                    spacing: 7

                    GridLayout {
                        Layout.fillWidth: true
                        columns: root.narrow ? 1 : 2
                        columnSpacing: 8
                        rowSpacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 9
                            EmailIcon {
                                name: entry.file.mimeType?.startsWith("image/") ? "image" : "document"
                                implicitWidth: 22
                                implicitHeight: 22
                                color: ShellTheme.appAccent("Emaild")
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 3
                                Detail {
                                    objectName: "emailReceivedName-" + entry.index
                                    text: entry.file.name || ""
                                    font.weight: Font.DemiBold
                                    font.pixelSize: 13
                                    color: ShellTheme.onSurface
                                }
                                Detail {
                                    objectName: "emailReceivedDetail-" + entry.index
                                    text: root.typeLabel(entry.file.mimeType) + " · " + (entry.file.encodedSize && !entry.copy
                                        ? qsTr("%1 encoded").arg(entry.size) : entry.size)
                                }
                            }
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignRight
                            spacing: 6
                            Action {
                                id: download
                                objectName: "emailReceivedDownload-" + entry.index
                                visible: !entry.copy && !!entry.file.downloadable
                                enabled: !root.modal && (!root.downloading || entry.fetching)
                                text: entry.fetching ? qsTr("Cancel") : entry.retry ? qsTr("Retry") : qsTr("Download")
                                Accessible.name: qsTr("%1 %2").arg(text).arg(entry.file.name || "")
                                Accessible.description: feedback.text
                                onClicked: {
                                    if (entry.fetching)
                                        root.mail.cancelAttachment();
                                    else
                                        root.mail.downloadAttachment(entry.file.id);
                                }
                            }
                            Action {
                                id: preview
                                objectName: "emailReceivedPreview-" + entry.index
                                visible: !!entry.copy
                                enabled: !root.downloading && !root.modal
                                text: qsTr("Preview")
                                Accessible.name: qsTr("Preview %1").arg(entry.file.name || "")
                                Accessible.description: entry.copy?.warning || ""
                                onClicked: {
                                    root.lastAction = preview;
                                    root.previewSource = root.currentSource;
                                    viewer.showFile(entry.copy);
                                }
                            }
                            Action {
                                id: save
                                objectName: "emailReceivedSave-" + entry.index
                                visible: !!entry.copy
                                enabled: !root.downloading && !root.modal
                                text: qsTr("Save as…")
                                Accessible.name: qsTr("Save %1 as…").arg(entry.file.name || "")
                                Accessible.description: entry.copy?.warning || ""
                                onClicked: {
                                    root.lastAction = save;
                                    exporter.saveAs(entry.copy);
                                }
                            }
                            Action {
                                objectName: "emailReceivedRelease-" + entry.index
                                visible: !!entry.copy
                                enabled: !root.downloading && !root.modal
                                implicitWidth: implicitHeight
                                horizontalPadding: 0
                                flat: true
                                text: "×"
                                font.pixelSize: 19
                                Accessible.name: qsTr("Remove local copy of %1").arg(entry.file.name || "")
                                ToolTip.visible: hovered || visualFocus
                                ToolTip.text: qsTr("Remove local copy. Saved files and the message stay unchanged.")
                                onClicked: {
                                    root.store.remove(entry.file.id);
                                    download.forceActiveFocus(Qt.TabFocusReason);
                                }
                            }
                        }
                    }
                    Detail {
                        objectName: "emailReceivedWarning-" + entry.index
                        text: entry.copy?.warning || ""
                        color: ShellTheme.warning
                    }
                    Detail {
                        id: feedback
                        objectName: "emailReceivedStatus-" + entry.index
                        color: entry.fetching ? ShellTheme.appAccent("Emaild")
                            : entry.downloadState === "failed" ? ShellTheme.error : ShellTheme.onSurfaceMuted
                        text: {
                            if (entry.copy)
                                return "";
                            if (!entry.file.downloadable)
                                return entry.file.size > root.store.byteLimit
                                    ? qsTr("This file exceeds the %1 download limit.").arg(Qt.locale().formattedDataSize(root.store.byteLimit, 0))
                                    : qsTr("This attachment isn’t available for download.");
                            if (entry.fetching) {
                                const title = root.transfer.all ? qsTr("Downloading %1 of %2")
                                    .arg(root.transfer.index).arg(root.transfer.total) : qsTr("Downloading");
                                return root.transfer.progress >= 0 ? qsTr("%1 · %2%").arg(title).arg(root.transfer.progress)
                                    : title + "…";
                            }
                            if (entry.downloadState === "limit")
                                return qsTr("Download limit reached. You can download up to %1 per file and %2 in total.")
                                    .arg(Qt.locale().formattedDataSize(root.store.byteLimit, 0))
                                    .arg(Qt.locale().formattedDataSize(root.store.totalLimit, 0));
                            if (entry.downloadState === "failed")
                                return qsTr("Couldn’t download this file. Check your connection and try again.");
                            return entry.downloadState === "cancelled" ? qsTr("Download cancelled.") : "";
                        }
                    }
                    ProgressBar {
                        objectName: "emailReceivedProgress-" + entry.index
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: entry.fetching
                        indeterminate: entry.fetching && root.transfer.progress < 0
                        value: entry.fetching ? Math.max(0, root.transfer.progress) / 100 : 0
                        palette.dark: ShellTheme.primary
                        palette.midlight: ShellTheme.outline
                        Accessible.name: feedback.text
                    }
                }
            }
        }
    }

    EmailAttachmentSave {
        id: exporter
        store: root.store
        locked: !root.visible || !root.mail.available
        onReturnFocus: viewer.visible ? viewer.focusSave() : root.restoreFocus()
    }
    EmailAttachmentViewer {
        id: viewer
        onContentChanged: {
            if (visible && file.mimeType?.startsWith("image/") && content.image?.startsWith("data:image/png;base64,")
                    && root.previewSource === root.currentSource && root.copies.some(item => item.id === file.id))
                root.thumbnail = {id: file.id, image: content.image};
        }
        calendarEligible: root.mail.reading?.calendarEligible === true
        reviewingReply: root.reviewingReply
        replyAvailable: !!root.mail.prepareCalendarReply && root.mail.available && root.mail.reading?.replyReady === true
            && !!root.mail.reading?.sourceScope && root.previewSource === root.currentSource
            && root.copies.some(copy => copy.id === viewer.file.id)
        onCalendarReplyRequested: (fileId, decision, content) => {
            if (viewer.offerReply && !viewer.reviewingReply)
                root.calendarReplyRequested(fileId, decision, content);
        }
        contactBook: root.contactBook
        store: root.store
        saver: exporter
        onClosed: root.restoreFocus()
    }
    ShellAppDialog {
        id: confirm
        objectName: "emailReceivedConfirm"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(430, parent ? parent.width - 32 : 430)
        modal: true
        focus: true
        title: qsTr("Download before saving?")
        closePolicy: Popup.CloseOnEscape
        onOpened: cancel.forceActiveFocus(Qt.TabFocusReason)
        onRejected: root.restoreFocus()
        contentItem: ColumnLayout {
            spacing: 12
            Detail {
                text: root.missing === 1 ? qsTr("Download the remaining attachment, then choose a folder for all files.")
                    : qsTr("Download %1 remaining attachments, then choose a folder for all files.").arg(root.missing)
                color: ShellTheme.onSurface
                font.pixelSize: 14
            }
            RowLayout {
                Layout.fillWidth: true
                Action {
                    id: cancel
                    objectName: "emailReceivedCancelBatch"
                    text: qsTr("Cancel")
                    onClicked: confirm.reject()
                }
                Item { Layout.fillWidth: true }
                Action {
                    objectName: "emailReceivedDownloadBatch"
                    text: qsTr("Download")
                    highlighted: true
                    onClicked: {
                        confirm.close();
                        root.savingBatch = true;
                        root.mail.downloadAllAttachments();
                    }
                }
            }
        }
    }
}
