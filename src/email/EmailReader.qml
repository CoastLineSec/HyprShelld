pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Rectangle {
    id: root
    readonly property color accent: ShellTheme.appAccent("Emaild")
    property bool showDetails: false
    color: ShellTheme.canvas
    radius: ControlMetrics.menuRadius
    property var message: ({})
    property var reading: ({})
    property bool htmlAvailable: false
    property alias attachmentArea: attachmentArea
    property string sourceAccount: ""
    property string sourceFolder: ""
    property bool lifecycleBlocked: false
    property bool showBackButton: false
    property bool canRespond: false
    property bool calendarReady: false
    signal calendarRequested(string messageId, bool dismiss)
    property bool contactsAvailable: false
    signal contactsRequested()
    property bool canManage: false
    property bool flagsReady: false
    property bool canOrganize: false
    property bool snoozeReady: false
    signal snoozeRequested(bool early)
    readonly property bool snoozed: !!message.snoozedUntilUtcMs
    signal organizeRequested()
    property string flagError: ""
    readonly property bool showFlags: canManage && hasMessage && !!message.metadataOnly
    signal flagRequested(string action)
    signal retryFlags()
    readonly property bool readComplete: ["loaded", "cached", "no-plain-text", "too-large"].includes(readState)
    readonly property bool showActions: readComplete && !!reading.replyReady && !!reading.sourceScope
    readonly property bool hasMessage: !!message && !!message.messageId
    readonly property string readState: hasMessage && message.metadataOnly === true
        && reading.messageId === message.messageId ? reading.state || "" : ""
    readonly property bool calendarEligible: (readState === "loaded" || readState === "cached")
        && reading.calendarEligible === true
    readonly property var suggestion: calendarEligible && reading.calendarSuggestion?.title && reading.calendarSuggestion.when
        ? reading.calendarSuggestion : null
    readonly property bool headersOnly: message.metadataOnly === true && readState !== "loaded" && readState !== "cached"
    readonly property string plainText: !hasMessage || headersOnly ? ""
        : message.metadataOnly === true ? reading.plainText || "" : message.bodyText || ""
    readonly property string statusText: {
        if (!hasMessage)
            return "";
        if (!headersOnly)
            return plainText || reading.attachments?.length ? "" : qsTr("This message is empty.");
        switch (readState) {
        case "loading": return reading.waitingForSend
            ? qsTr("Waiting for this account to finish sending or checking…") : qsTr("Loading message…");
        case "no-plain-text": return qsTr("This message has no readable text. Remote content stays blocked.");
        case "too-large": return qsTr("This message is too large to display safely.");
        case "needs-sync": return qsTr("Sync this mailbox, then open the message again.");
        case "busy": return qsTr("Emaild is busy. Try again when the current request finishes.");
        case "cancelled": return qsTr("Loading stopped.");
        case "unavailable": return qsTr("Couldn’t load this message. Check your connection and try again.");
        default: return qsTr("Only the message headers are shown.");
        }
    }
    readonly property string sender: message.senderName || message.senderAddress || qsTr("Unknown sender")
    readonly property string messageKey: hasMessage ? JSON.stringify([message.profileId, message.folderId, message.messageId]) : ""
    signal backRequested()
    signal readRequested()
    signal respondRequested(string operation)
    signal checkAttachmentsRequested()
    signal linkReviewRequested(Item source)

    clip: true
    onMessageKeyChanged: {
        showDetails = false;
        const viewport = scroll.contentItem as Flickable;
        if (viewport)
            viewport.contentY = viewport.originY;
        body.deselect();
    }

    component EventDetail: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
    }

    component FlagAction: EmailButton {
        id: button
        required property string operation
        required property string symbol
        visible: root.showFlags
        enabled: root.flagsReady
        flat: true
        implicitHeight: 38
        implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding
        horizontalPadding: tools.width < 340 ? 5 : 9
        Accessible.name: text
        ToolTip.visible: hovered
        ToolTip.text: text
        ToolTip.delay: 350
        onClicked: operation === "organize" ? root.organizeRequested() : root.flagRequested(operation)
        contentItem: RowLayout {
            spacing: 6
            EmailIcon {
                name: button.symbol
                color: !button.enabled ? ShellTheme.onSurfaceDisabled
                    : button.symbol === "starred" && !ControlMetrics.highContrast
                    ? ShellTheme.warning : ShellTheme.onSurfaceMuted
            }
            Label {
                visible: tools.width >= 880
                text: button.text
                font: button.font
                color: !button.enabled ? ShellTheme.onSurfaceDisabled : button.operation === "reply" ? root.accent : ShellTheme.onSurface
            }
        }
    }

    component Response: EmailButton {
        id: button
        required property string operation
        required property string key
        objectName: "emailRespond-" + operation
        visible: root.showActions
        enabled: root.canRespond
        implicitHeight: 34
        implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding
        horizontalPadding: root.width < 400 ? 8 : 14
        background: Rectangle {
            radius: ControlMetrics.structured ? 4 : 9
            color: button.down ? ShellTheme.surfacePressed
                : button.hovered ? ShellTheme.surfaceHover : button.operation === "reply"
                    ? ShellTheme.selection(root.accent) : ShellTheme.soft
            border.width: button.visualFocus ? ControlMetrics.focusWidth : button.operation === "reply" ? 0 : 1
            border.color: button.visualFocus ? ControlMetrics.focusColor : ShellTheme.divider
        }
        Accessible.name: text
        Accessible.description: key
        ToolTip.text: text + " (" + key + ")"
        ToolTip.visible: hovered
        ToolTip.delay: 500
        onClicked: root.respondRequested(operation)
        Shortcut {
            sequence: button.key
            enabled: button.visible && button.enabled
            onActivated: button.click()
        }
        contentItem: RowLayout {
            spacing: 6
            EmailIcon {
                visible: root.width >= 394
                name: button.operation
                color: !button.enabled ? ShellTheme.onSurfaceDisabled : button.operation === "reply" ? root.accent : ShellTheme.onSurfaceMuted
            }
            Label {
                text: button.text
                font: button.font
                color: !button.enabled ? ShellTheme.onSurfaceDisabled : button.operation === "reply" ? root.accent : ShellTheme.onSurface
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: ControlMetrics.precise ? 14 : root.width < 400 ? 16 : 27
        anchors.topMargin: 12
        anchors.bottomMargin: 16
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            visible: root.showFlags && !!root.flagError
            Label {
                objectName: "emailReaderFlagError"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.flagError
                textFormat: Text.PlainText
                color: ShellTheme.error
                wrapMode: Text.Wrap
            }
            EmailButton {
                objectName: "emailRetryReaderFlag"
                enabled: root.flagsReady
                text: qsTr("Retry")
                implicitHeight: 36
                onClicked: root.retryFlags()
            }
        }

        ShellScrollView {
            id: scroll
            objectName: "emailReaderScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.hasMessage
            contentWidth: availableWidth
            stableGutter: true
            revealFocus: true
            clip: true
            activeFocusOnTab: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: scroll.availableWidth
                spacing: ControlMetrics.precise ? 8 : 10

                RowLayout {
                    id: tools
                    visible: root.hasMessage || root.showBackButton
                    Layout.fillWidth: true
                    spacing: 4
                    EmailButton {
                        objectName: "emailReaderBack"
                        visible: root.showBackButton
                        text: qsTr("Back")
                        enabled: !root.lifecycleBlocked
                        onClicked: root.backRequested()
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.message.subject || qsTr("No subject")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurface
                        font.pixelSize: ControlMetrics.precise || root.width < 400 ? 18 : 21
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }

                    FlagAction {
                        objectName: "emailToggleRead"
                        text: root.message.unread ? qsTr("Mark as read") : qsTr("Mark as unread")
                        operation: root.message.unread ? "read" : "unread"
                        symbol: root.message.unread ? "read" : "mail"
                    }
                    FlagAction {
                        objectName: "emailToggleStar"
                        text: root.message.flagged ? qsTr("Unstar") : qsTr("Star")
                        operation: root.message.flagged ? "unstar" : "star"
                        symbol: root.message.flagged ? "starred" : "star"
                    }
                    FlagAction {
                        objectName: "emailOrganizeMessage"
                        visible: root.showFlags && root.canOrganize
                        text: qsTr("Organize…")
                        operation: "organize"
                        symbol: "folder"
                    }
                }

                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.divider }

                ColumnLayout {
                    visible: root.message.canSnooze === true
                    Layout.fillWidth: true
                    spacing: 6
                    Label {
                        objectName: "emailReaderReturnTime"
                        visible: root.snoozed
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.snoozed ? qsTr("Returns %1").arg(ShellTime.formatDateTime(
                            new Date(root.message.snoozedUntilUtcMs), false, true)) : ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        font.weight: Font.Medium
                        color: root.accent
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        EmailButton {
                            id: snooze
                            objectName: "emailSnoozeMessage"
                            text: root.snoozed ? qsTr("Reschedule…") : qsTr("Snooze…")
                            enabled: root.snoozeReady
                            implicitHeight: 34
                            implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding
                            horizontalPadding: 10
                            Accessible.name: text
                            Accessible.description: qsTr("Ctrl+Alt+S")
                            ToolTip.text: text + " (Ctrl+Alt+S)"
                            ToolTip.visible: hovered
                            ToolTip.delay: 350
                            contentItem: RowLayout {
                                spacing: 6
                                EmailIcon {
                                    name: "snoozed"
                                    color: snooze.enabled ? root.accent : ShellTheme.onSurfaceDisabled
                                }
                                Label {
                                    text: snooze.text
                                    font: snooze.font
                                    color: snooze.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                                }
                            }
                            onClicked: root.snoozeRequested(false)
                        }
                        EmailButton {
                            objectName: "emailReturnMessage"
                            visible: root.snoozed
                            enabled: root.snoozeReady
                            text: qsTr("Return now")
                            implicitHeight: 34
                            horizontalPadding: 10
                            onClicked: root.snoozeRequested(true)
                        }
                        Item { Layout.fillWidth: true }
                    }
                }

                Label {
                    objectName: "emailReplySyncNotice"
                    Layout.fillWidth: true
                    visible: root.readComplete && !root.showActions
                    text: qsTr("Sync this mailbox and reopen the message to reply or forward.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }

                RowLayout {
                    id: senderRow
                    Layout.fillWidth: true
                    spacing: 10
                    EmailAvatar {
                        id: senderAvatar
                        name: root.sender
                        sender: true
                        colorSlot: root.message.accountColorSlot || ""
                        accent: ShellTheme.standardAccent ? "#9059cd" : ShellTheme.primary
                        implicitWidth: 42
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 3
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                // Bound the name independently of the row it helps size.
                                Layout.maximumWidth: Math.max(0, scroll.availableWidth - senderAvatar.implicitWidth
                                    - 2 * senderRow.spacing - Math.min(receivedDetails.implicitWidth, receivedDetails.Layout.maximumWidth)) * 0.61
                                Layout.minimumWidth: 0
                                text: root.sender
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: ShellTheme.onSurface
                                font.pixelSize: 14
                                font.weight: Font.DemiBold
                            }
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                visible: !!text
                                text: root.message.senderName && root.message.senderName !== root.message.senderAddress
                                    ? root.message.senderAddress || "" : ""
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Label {
                                Layout.minimumWidth: 0
                                text: root.message.recipients ? qsTr("To / Cc  %1").arg(root.message.recipients) : qsTr("Details")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                            }
                            ShellAction {
                                id: expandHeader
                                glyph: root.showDetails ? "chevron-down" : "chevron-right"
                                glyphSize: 13
                                implicitHeight: 20
                                hint: root.showDetails ? qsTr("Hide message details") : qsTr("Show message details")
                                onClicked: root.showDetails = !root.showDetails
                            }
                            Item { Layout.fillWidth: true }
                        }
                    }
                    ColumnLayout {
                        id: receivedDetails
                        Layout.maximumWidth: scroll.availableWidth * 0.32
                        spacing: 3
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            horizontalAlignment: Text.AlignRight
                            text: root.message.receivedAtUtcMs
                                ? ShellTime.formatDateTime(new Date(root.message.receivedAtUtcMs), false)
                                : root.message.receivedLabel || ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: ShellTheme.onSurface
                            font.pixelSize: 12
                        }
                        Label {
                            objectName: "emailReaderSafetyLabel"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignRight
                            text: root.headersOnly ? qsTr("Headers only")
                                : root.readState === "cached" ? qsTr("Offline copy")
                                : formatted.showing ? qsTr("Formatted") : qsTr("Plain text")
                            wrapMode: Text.Wrap
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 11
                        }
                    }
                }

                Label {
                    objectName: "emailReaderAccount"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !!text && (root.showDetails || root.headersOnly || !!root.message.accountName || !!root.message.folderName)
                    text: [root.message.accountName || root.sourceAccount,
                        root.message.folderName || root.sourceFolder].filter(Boolean).join(" · ")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: root.accent
                    font.weight: Font.Medium
                }
                RowLayout {
                    id: recipientsRow
                    // The scroll viewport depends on this row's visibility.
                    // Measure against the pane, avoiding a resize feedback loop.
                    readonly property bool showJump: attachmentArea.visible
                        && (formatted.showing ? formatted.implicitHeight : body.implicitHeight) > root.height * 0.6
                    Layout.fillWidth: true
                    visible: (root.showDetails && !!root.message.recipients) || showJump || showContacts
                    readonly property bool showContacts: root.contactsAvailable && root.showActions && !!root.reading.contactMailboxes?.length
                    Label {
                        objectName: "emailReaderRecipients"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: root.showDetails && !!text
                        text: root.message.recipients ? qsTr("To / Cc  %1").arg(root.message.recipients) : ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurface
                        font.pixelSize: 13
                    }
                    ShellAction {
                        id: contactButton
                        objectName: "emailReaderContacts"
                        visible: recipientsRow.showContacts
                        enabled: root.canRespond
                        glyph: "users"
                        hint: qsTr("Contacts…")
                        Accessible.name: qsTr("View or save the sender or a visible recipient in Contacts")
                        implicitHeight: ControlMetrics.precise ? 30 : 34
                        horizontalPadding: 10
                        onClicked: root.contactsRequested()
                    }
                    Item { Layout.fillWidth: true; visible: !root.showDetails }
                    EmailButton {
                        objectName: "emailJumpAttachments"
                        visible: recipientsRow.showJump
                        enabled: !root.lifecycleBlocked
                        text: qsTr("Attachments")
                        Accessible.name: qsTr("Go to attachments")
                        implicitHeight: ControlMetrics.precise ? 30 : 34
                        implicitWidth: contentItem.implicitWidth + horizontalPadding * 2 + 2
                        onClicked: {
                            const view = scroll.contentItem as Flickable;
                            view.contentY = Math.max(view.originY,
                                Math.min(attachmentArea.y, view.originY + view.contentHeight - view.height));
                            attachmentArea.forceActiveFocus(Qt.TabFocusReason);
                        }
                    }
                }
                EventDetail {
                    objectName: "emailCalendarStatus"
                    text: root.calendarEligible && !root.suggestion && !root.lifecycleBlocked
                        ? root.reading.calendarStatus || "" : ""
                    visible: !!text
                    color: root.accent
                    font.weight: Font.DemiBold
                }
                ShellSectionBackground {
                    id: eventCard
                    objectName: "emailCalendarSuggestion"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !!root.suggestion
                    enabled: visible && root.calendarReady && !root.lifecycleBlocked && !root.reading.calendarBusy
                    implicitHeight: eventDetails.implicitHeight + eventDetails.anchors.margins * 2
                    color: ShellTheme.well
                    emphasis: ControlMetrics.highContrast ? ShellTheme.onSurface : Qt.alpha(ShellTheme.primary, 0.34)
                    ColumnLayout {
                        id: eventDetails
                        anchors.fill: parent
                        anchors.margins: ControlMetrics.precise || eventCard.width < 340 ? 10 : 14
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            EmailIcon { name: "snoozed"; color: root.accent }
                            EventDetail {
                                text: root.suggestion?.action === "update" ? qsTr("Schedule change")
                                    : root.suggestion?.action === "cancel" ? qsTr("Cancellation")
                                    : root.suggestion?.added ? qsTr("Added to Calendar") : qsTr("Event detected")
                                font.weight: Font.DemiBold
                                font.pixelSize: 13
                                color: root.accent
                            }
                            EmailButton {
                                objectName: "emailCalendarSuggestionDismiss"
                                flat: true
                                text: qsTr("Dismiss")
                                Accessible.name: qsTr("Dismiss this calendar suggestion")
                                implicitHeight: ControlMetrics.precise ? 30 : 34
                                implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding + 2
                                horizontalPadding: 8
                                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                                Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                                onClicked: root.calendarRequested(root.message.messageId, true)
                            }
                        }
                        EventDetail {
                            objectName: "emailCalendarSuggestionTitle"
                            text: root.suggestion?.title || ""
                            font.pixelSize: ControlMetrics.precise ? 16 : 18
                            font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        EventDetail {
                            objectName: "emailCalendarSuggestionTime"
                            text: root.suggestion?.when || ""
                        }
                        EventDetail {
                            objectName: "emailCalendarSuggestionEstimate"
                            visible: root.suggestion?.estimatedEnd === true
                            text: qsTr("Check the estimated end time before saving.")
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 12
                        }
                        EventDetail {
                            objectName: "emailCalendarSuggestionLocation"
                            visible: !!text
                            text: root.suggestion?.location || ""
                            color: ShellTheme.onSurfaceMuted
                        }
                        LocationActions {
                            objectName: "emailCalendarSuggestionActions"
                            destination: root.suggestion?.location || ""
                        }
                        EmailButton {
                            objectName: "emailCalendarSuggestionAdd"
                            Layout.topMargin: 4
                            Layout.maximumWidth: eventDetails.width
                            implicitHeight: ControlMetrics.precise ? 34 : 40
                            implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding + 2
                            highlighted: true
                            text: root.reading.calendarBusy ? (root.reading.calendarStatus ? qsTr("Checking…") : qsTr("Opening…"))
                                : root.suggestion?.action === "update" ? qsTr("Review Changes")
                                : root.suggestion?.action === "cancel" ? qsTr("Review Cancellation")
                                : root.suggestion?.added ? qsTr("View Event")
                                : root.suggestion?.external ? qsTr("Open in Default Calendar") : qsTr("Add to Calendar")
                            Accessible.description: qsTr("Review event details before saving")
                            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                            Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                            onClicked: root.calendarRequested(root.message.messageId, false)
                        }
                        EventDetail {
                            objectName: "emailCalendarSuggestionError"
                            visible: !!text
                            text: root.suggestion ? root.reading.calendarError || "" : ""
                            color: ShellTheme.error
                            Accessible.role: Accessible.AlertMessage
                        }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: remoteCopy.implicitHeight + 20
                    visible: !root.message.metadataOnly && root.message.remoteContentBlocked === true
                    radius: ControlMetrics.fieldRadius
                    color: ShellTheme.warningContainer
                    border.color: ShellTheme.warningOutline
                    Label {
                        id: remoteCopy
                        anchors.fill: parent
                        anchors.margins: 10
                        text: qsTr("Remote images are blocked. Loading them can reveal your IP address and that you opened this message.")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: ShellTheme.warningContainerForeground
                        font.pixelSize: 12
                    }
                }
                Label {
                    objectName: "emailReaderMetadataCopy"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !!root.statusText
                    text: root.statusText
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 14
                    lineHeight: 1.2
                }
                EmailButton {
                    objectName: "emailReadMessage"
                    Layout.alignment: Qt.AlignLeft
                    Layout.maximumWidth: scroll.availableWidth
                    visible: root.headersOnly && ["", "unavailable", "busy", "cancelled"].includes(root.readState)
                    enabled: !root.lifecycleBlocked
                    text: root.readState ? qsTr("Try again") : qsTr("Read message")
                    onClicked: root.readRequested()
                }
                EmailButton {
                    id: reviewLinks
                    objectName: "emailReviewLinks"
                    readonly property int count: !root.headersOnly && root.readComplete ? root.reading.links?.length || 0 : 0
                    visible: count > 0
                    enabled: root.canRespond && !root.lifecycleBlocked
                    Layout.alignment: Qt.AlignLeft
                    Layout.maximumWidth: scroll.availableWidth
                    implicitHeight: ControlMetrics.precise ? 32 : 36
                    implicitWidth: contentItem.implicitWidth + horizontalPadding * 2 + 2
                    text: qsTr("Review links (%1)").arg(count)
                    Accessible.description: qsTr("Check destinations before opening a browser")
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                    onClicked: root.linkReviewRequested(reviewLinks)
                }
                EmailFormattedBody {
                    id: formatted
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    messageKey: root.messageKey
                    rendererAvailable: root.htmlAvailable
                    viewport: scroll.contentItem as Flickable
                    fragment: !root.headersOnly && root.hasMessage && root.message.metadataOnly
                        && !root.lifecycleBlocked ? root.reading.htmlText || "" : ""
                }
                TextEdit {
                    id: body
                    objectName: "emailBody"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !!root.plainText && !formatted.showing
                    text: root.plainText
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    activeFocusOnTab: true
                    Accessible.name: qsTr("Message text")
                    wrapMode: TextEdit.Wrap
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: ControlMetrics.precise ? 14 : 15
                    color: ShellTheme.onSurface
                    selectionColor: ShellTheme.primary
                    selectedTextColor: ShellTheme.primaryForeground
                }

                Label {
                    objectName: "emailCheckAttachmentsFailure"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: root.readState === "cached" && root.reading.checkFailed === true
                    text: qsTr("Couldn’t check attachments. Check your connection and try again.")
                    wrapMode: Text.Wrap
                    color: ShellTheme.error
                }
                EmailButton {
                    objectName: "emailCheckAttachments"
                    visible: root.readState === "cached" && root.reading.checkAttachments === true
                    Layout.alignment: Qt.AlignLeft
                    Layout.maximumWidth: scroll.availableWidth
                    enabled: !root.lifecycleBlocked
                    text: qsTr("Check for attachments")
                    Accessible.description: qsTr("Check the server for attachments to this offline copy")
                    onClicked: root.checkAttachmentsRequested()
                }
                Item {
                    id: attachmentArea
                    implicitHeight: childrenRect.height
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: implicitHeight > 0
                }
            }
        }

        RowLayout {
            visible: root.showActions
            Layout.fillWidth: true
            spacing: 9
            Response { operation: "reply"; text: qsTr("Reply"); key: "Ctrl+R" }
            Response { operation: "replyAll"; text: qsTr("Reply All"); key: "Ctrl+Shift+R" }
            Response { operation: "forward"; text: qsTr("Forward"); key: "Ctrl+Shift+F" }
            Item { Layout.fillWidth: true }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !root.hasMessage
            spacing: 14
            Item { Layout.fillHeight: true }
            EmailIcon {
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 46
                implicitHeight: 46
                color: root.accent
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Select a message")
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            Item { Layout.fillHeight: true }
        }
    }
}
