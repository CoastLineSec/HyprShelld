pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: viewer

    property bool calendarEligible: false
    property bool replyAvailable: false
    property bool reviewingReply: false
    readonly property bool offerReply: calendar && calendarEligible && replyAvailable
        && content.action !== "cancel" && !!content.organizer && !!content.replyIdentities?.length
    signal calendarReplyRequested(string fileId, string decision, var content)
    property var contactBook: null
    property string contactStatus: ""
    readonly property bool contact: content.kind === "vcard"
    required property var store
    required property EmailAttachmentSave saver
    property var file: ({})
    property var content: ({})
    property bool loading: false
    readonly property bool calendar: content.kind === "calendar"
    readonly property bool compact: calendar || file.mimeType === "text/calendar" || /\.ics$/i.test(file.name || "")
    readonly property string day: calendar ? content.date || "" : ""
    readonly property int page: content.page || 0
    readonly property int pages: content.pageCount || 0
    readonly property string pageLabel: qsTr("Page %1 of %2").arg(page + 1).arg(pages)

    function showFile(item) {
        file = item;
        store.cancelExport();
        loading = true;
        open();
        store.preview(file.id);
    }
    function showPage(index) {
        if (loading || saver.busy || index === page || index < 0 || index >= pages)
            return;
        loading = true;
        store.preview(file.id, index);
    }
    function focusSave() {
        if (visible && !saver.busy)
            saveButton.forceActiveFocus(Qt.TabFocusReason);
    }

    objectName: "emailAttachmentDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(compact ? 568 : 760, parent ? parent.width - 32 : 760)
    height: Math.min(compact ? offerReply ? 580 : 448 : 640, parent ? parent.height - 32 : 640)
    modal: true
    focus: true
    title: calendar ? qsTr("Calendar attachment")
        : contact ? qsTr("Contact card") : qsTr("Attachment preview")
    closePolicy: saver.busy || reviewingReply ? Popup.NoAutoClose : Popup.CloseOnEscape
    onOpened: focusSave()
    onClosed: {
        contactStatus = "";
        file = {};
        content = {};
        loading = false;
    }
    Connections {
        target: viewer.store
        function onPreviewReady(id, content) {
            if (viewer.visible && viewer.file.id === id) {
                viewer.content = content;
                viewer.loading = false;
            }
        }
    }
    Shortcut {
        sequences: [StandardKey.Save]
        enabled: viewer.visible && !viewer.saver.busy && !viewer.reviewingReply
        onActivated: viewer.saver.saveAs(viewer.file)
    }

    component Detail: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
        font.pixelSize: 14
    }

    component ReplyChoice: EmailButton {
        required property string decision
        objectName: "emailInvitation-" + decision
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: ControlMetrics.precise ? 34 : 40
        horizontalPadding: 8
        Accessible.description: qsTr("Review a reply draft before sending")
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
        onClicked: viewer.calendarReplyRequested(viewer.file.id, decision, viewer.content)
    }

    contentItem: ColumnLayout {
        enabled: !viewer.reviewingReply
        spacing: 8
        Keys.onPressed: event => {
            if (viewer.calendar && !viewer.saver.busy) {
                const area = invitation.contentItem as Flickable;
                if (!area)
                    return;
                const last = area.originY + Math.max(0, area.contentHeight - area.height);
                switch (event.key) {
                case Qt.Key_PageUp: area.contentY = Math.max(area.originY, area.contentY - area.height); break;
                case Qt.Key_PageDown: area.contentY = Math.min(last, area.contentY + area.height); break;
                case Qt.Key_Home: area.contentY = area.originY; break;
                case Qt.Key_End: area.contentY = last; break;
                default: return;
                }
                event.accepted = true;
                return;
            }
            if (!viewer.pages || viewer.saver.busy)
                return;
            switch (event.key) {
            case Qt.Key_PageUp: case Qt.Key_Left: viewer.showPage(viewer.page - 1); break;
            case Qt.Key_PageDown: case Qt.Key_Right: viewer.showPage(viewer.page + 1); break;
            case Qt.Key_Home: viewer.showPage(0); break;
            case Qt.Key_End: viewer.showPage(viewer.pages - 1); break;
            default: return;
            }
            event.accepted = true;
        }
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: viewer.file.name || ""
                textFormat: Text.PlainText
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
                color: ShellTheme.onSurface
            }
            Label {
                text: Qt.locale().formattedDataSize(viewer.file.size || 0, 1)
                    + (viewer.content.truncated ? qsTr(" · Showing the first 16 KiB") : "")
                color: ShellTheme.onSurfaceMuted
            }
        }
        Detail {
            id: caution
            objectName: "emailAttachmentWarning"
            visible: !!text
            text: viewer.file.warning || ""
            padding: 10
            color: ShellTheme.warningContainerForeground
            background: Rectangle {
                radius: ControlMetrics.fieldRadius
                color: ShellTheme.warningContainer
                border.color: ShellTheme.warningOutline
            }
        }
        Image {
            objectName: "emailAttachmentImage"
            visible: !!viewer.content.image
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            fillMode: Image.PreserveAspectFit
            source: viewer.content.image || ""
            cache: false
            Accessible.role: Accessible.Graphic
            Accessible.name: (viewer.file.name || "") + (viewer.pages ? " · " + viewer.pageLabel : "")
        }
        ShellScrollView {
            id: invitation
            objectName: "emailInvitation"
            revealFocus: true
            visible: viewer.calendar
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            clip: true
            contentWidth: availableWidth
            stableGutter: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            onVisibleChanged: {
                const area = contentItem as Flickable;
                if (visible && area)
                    area.contentY = area.originY;
            }
            ColumnLayout {
                width: invitation.availableWidth
                spacing: ControlMetrics.panelGap + 6
                Rectangle {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    implicitHeight: summary.implicitHeight + summary.anchors.margins * 2
                    radius: ControlMetrics.fieldRadius
                    color: ShellTheme.well
                    border.width: ControlMetrics.borderWidth
                    border.color: ShellTheme.outline
                    RowLayout {
                        id: summary
                        anchors.fill: parent
                        anchors.margins: ControlMetrics.precise ? 12 : 16
                        spacing: 14
                        Rectangle {
                            visible: !!viewer.day
                            implicitWidth: 66
                            implicitHeight: 70
                            radius: ControlMetrics.fieldRadius
                            color: ShellTheme.primaryContainer
                            Accessible.ignored: true
                            Column {
                                anchors.centerIn: parent
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: viewer.day ? Qt.formatDate(new Date(viewer.day + "T12:00:00"), "MMM") : ""
                                    textFormat: Text.PlainText
                                    color: ShellTheme.primaryContainerForeground
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: viewer.day ? Number(viewer.day.slice(-2)) : ""
                                    color: ShellTheme.primaryContainerForeground
                                    font.pixelSize: 26
                                    font.weight: Font.DemiBold
                                }
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 5
                            Detail {
                                objectName: "emailInvitationMethod"
                                text: viewer.content.method || qsTr("Calendar event")
                                color: ShellTheme.accentText
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Detail {
                                objectName: "emailInvitationTitle"
                                text: viewer.content.title || qsTr("Untitled event")
                                font.pixelSize: ControlMetrics.precise ? 18 : 21
                                font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                            }
                            Detail {
                                objectName: "emailInvitationTime"
                                text: viewer.content.time || viewer.day || qsTr("Time unavailable")
                            }
                        }
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    visible: !!viewer.content.location || !!viewer.content.organizer
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 8
                    Detail {
                        visible: !!viewer.content.location
                        Layout.alignment: Qt.AlignTop
                        Layout.fillWidth: false
                        Layout.minimumWidth: implicitWidth
                        text: qsTr("Location")
                        color: ShellTheme.onSurfaceMuted
                    }
                    Detail {
                        objectName: "emailInvitationLocation"
                        visible: !!text
                        text: viewer.content.location || ""
                    }
                    Detail {
                        visible: !!viewer.content.organizer
                        Layout.alignment: Qt.AlignTop
                        Layout.fillWidth: false
                        Layout.minimumWidth: implicitWidth
                        text: qsTr("Organizer")
                        color: ShellTheme.onSurfaceMuted
                    }
                    Detail {
                        objectName: "emailInvitationOrganizer"
                        visible: !!text
                        text: viewer.content.organizer || ""
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: viewer.offerReply
                    enabled: visible && !viewer.loading && !viewer.saver.busy && !viewer.store.calendarBusy
                    spacing: 8
                    ReplyChoice { text: qsTr("Accept…"); decision: "accept" }
                    ReplyChoice { text: qsTr("Tentative…"); decision: "tentative" }
                    ReplyChoice { text: qsTr("Decline…"); decision: "decline" }
                }
                LocationActions {
                    objectName: "emailInvitationActions"
                    destination: viewer.calendar ? viewer.content.location || "" : ""
                    enabled: !viewer.loading && !viewer.saver.busy
                }
                Detail {
                    objectName: "emailInvitationDetails"
                    visible: !!text
                    text: viewer.content.description || ""
                }
                EmailButton {
                    objectName: "emailInvitationAdd"
                    visible: viewer.calendarEligible && viewer.content.canAdd === true && !!viewer.store?.addCalendarEvent
                    enabled: visible && !viewer.loading && !viewer.saver.busy && !viewer.store.calendarBusy
                    highlighted: true
                    text: viewer.content.action === "update" ? qsTr("Review Changes")
                        : viewer.content.action === "cancel" ? qsTr("Review Cancellation")
                        : viewer.store?.eventAdded ? qsTr("View Event")
                        : viewer.content.external ? qsTr("Open in Default Calendar") : qsTr("Add to Calendar")
                    Layout.maximumWidth: invitation.availableWidth
                    implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding + 2
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                    onClicked: viewer.store.addCalendarEvent(viewer.file.id)
                }
                Detail {
                    text: viewer.calendarEligible && viewer.content.canAdd && viewer.content.action
                        ? qsTr("Check the saved event before making changes. Opening it sends no reply.")
                        : viewer.calendarEligible && viewer.content.canAdd && viewer.store?.eventAdded
                        ? qsTr("Added to Calendar. Open to check the current event.")
                        : viewer.calendarEligible && viewer.content.canAdd
                        ? (viewer.content.estimatedEnd ? qsTr("The end time is estimated. ") : "")
                          + qsTr("Review a personal copy. This does not send a reply.")
                        : viewer.day
                        ? qsTr("Calendard receives only the date. Viewing the day adds no event and sends no reply.")
                        : qsTr("The local date could not be determined. No event was added or reply sent.")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 13
                }
            }
        }
        ShellScrollView {
            visible: !viewer.calendar && !!viewer.content.text
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ShellTextArea {
                objectName: "emailAttachmentText"
                text: viewer.calendar ? "" : viewer.content.text || ""
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                padding: 12
                readOnly: true
                selectByMouse: true
            }
        }
        Label {
            visible: !viewer.calendar && !viewer.content.image && !viewer.content.text
            Layout.fillHeight: true
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: viewer.loading ? qsTr("Preparing preview…") : viewer.content.error
                || (viewer.file.size === 0 ? qsTr("This file is empty.") : qsTr("No inline preview is available for this file."))
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
        }
        Detail {
            objectName: "emailContactStatus"
            visible: viewer.contact && !!viewer.contactBook
            text: viewer.contactBook?.error || viewer.contactStatus
                || qsTr("Contacts will show the cards and possible duplicates before you import.")
            color: viewer.contactBook?.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
        }
        EmailButton {
            objectName: "emailReviewContact"
            visible: viewer.contact && !!viewer.contactBook
            Layout.alignment: Qt.AlignHCenter
            enabled: visible && !viewer.saver.busy && !viewer.contactBook?.busy
            text: qsTr("Review in Contacts…")
            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
            Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
            onClicked: {
                if (viewer.store.reviewContact(viewer.file.id, viewer.contactBook))
                    viewer.close();
                else
                    viewer.contactStatus = qsTr("Cannot open this card. Check Contacts or reopen the attachment.");
            }
        }
        Detail {
            objectName: "emailInvitationError"
            visible: !!text
            text: viewer.calendar ? viewer.store?.calendarError || "" : ""
            color: ShellTheme.error
        }
        Label {
            visible: !!text
            Layout.fillWidth: true
            text: viewer.saver.status
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: viewer.saver.failed ? ShellTheme.error : ShellTheme.onSurfaceMuted
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            EmailButton {
                objectName: "emailInvitationOpenDay"
                visible: viewer.calendar && !!viewer.store?.openCalendarDay
                enabled: visible && !!viewer.day && !viewer.saver.busy && !viewer.store.calendarBusy
                text: viewer.store?.calendarBusy ? qsTr("Opening…") : qsTr("View day in Calendard")
                implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
                Accessible.description: qsTr("Open the date without adding an event or sending a reply")
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
                onClicked: viewer.store.openCalendarDay()
            }
            EmailButton {
                objectName: "emailAttachmentPreviousPage"
                visible: viewer.pages > 1
                enabled: viewer.page > 0 && !viewer.loading && !viewer.saver.busy
                implicitWidth: 36
                horizontalPadding: 0
                text: mirrored ? "›" : "‹"
                font.pixelSize: 22
                Accessible.name: qsTr("Previous page")
                onClicked: viewer.showPage(viewer.page - 1)
            }
            Label {
                objectName: "emailAttachmentPage"
                visible: viewer.pages > 0
                text: viewer.loading ? qsTr("Loading…") : viewer.pageLabel
                color: ShellTheme.onSurface
            }
            EmailButton {
                objectName: "emailAttachmentNextPage"
                visible: viewer.pages > 1
                enabled: viewer.page + 1 < viewer.pages && !viewer.loading && !viewer.saver.busy
                implicitWidth: 36
                horizontalPadding: 0
                text: mirrored ? "‹" : "›"
                font.pixelSize: 22
                Accessible.name: qsTr("Next page")
                onClicked: viewer.showPage(viewer.page + 1)
            }
            Item { Layout.fillWidth: true }
            EmailButton {
                id: saveButton
                objectName: "emailAttachmentSaveAs"
                text: qsTr("Save as…")
                implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
                highlighted: true
                enabled: !viewer.saver.busy
                Accessible.description: [caution.text, qsTr("Save a copy of this attachment · Ctrl+S")].filter(Boolean).join(" · ")
                onClicked: viewer.saver.saveAs(viewer.file)
            }
            EmailButton {
                objectName: "emailAttachmentClose"
                text: qsTr("Close")
                implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
                enabled: !viewer.saver.busy
                onClicked: viewer.close()
            }
        }
    }
}
