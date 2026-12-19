pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root

    required property var preferences
    required property var mail
    property string preferredProfileId: ""
    property var contactBook: null
    readonly property var contactProfile: recipientDialog.visible ? recipientDialog.profile || null : null
    property bool lifecycleBlocked: false
    property string originalDensity: "comfortable"
    property string originalReadingPane: "right"
    property int originalUndoSendSeconds: 10
    property bool originalAttachmentReminders: true
    property var originalCalendar: calendarChoices({})
    property var draftCalendar: originalCalendar
    property string draftDensity: "comfortable"
    property string draftReadingPane: "right"
    property int draftUndoSendSeconds: 10
    property bool draftAttachmentReminders: true
    property bool awaitingSave: false
    property var senderChanges: ({})
    property var conversationChanges: ({})
    readonly property var conversationAccounts: Array.from(mail.profiles || []).filter(row =>
        row.syncEligible && !row.unified && row.draftScope && typeof row.conversationView === "boolean")
    property string savingSyncScope: ""
    property string savingScope: ""
    property var savingSignature: null
    readonly property var inputMethod: Qt.inputMethod
    property string senderError: ""
    readonly property var accounts: Array.from(mail.profiles || []).filter(profile => profile.syncEligible
        && profile.draftScope && !profile.unified && profile.identityState && profile.identityState !== "unsupported")
    readonly property bool generalChanged: draftDensity !== originalDensity || draftReadingPane !== originalReadingPane
        || draftUndoSendSeconds !== originalUndoSendSeconds || draftAttachmentReminders !== originalAttachmentReminders
        || Object.keys(conversationChanges).length > 0
    readonly property bool calendarChanged: Object.keys(draftCalendar).some(key => draftCalendar[key] !== originalCalendar[key])
    readonly property bool dirty: visible && (generalChanged || calendarChanged || syncPanel.dirty || mailboxDialog.dirty
        || signaturePanel.dirty || Object.keys(senderChanges).length > 0)
    readonly property var densityIds: ["comfortable", "compact"]
    readonly property var readingPaneIds: ["right", "hidden"]
    readonly property var undoSendOptions: [0, 5, 10, 20, 30]

    objectName: "emailPreferences"
    modal: true
    closePolicy: Popup.NoAutoClose
    title: qsTr("Emaild preferences")
    width: Math.min(460, parent ? parent.width - 24 : 460)
    height: Math.min(parent ? parent.height - 24 : 520,
        implicitHeaderHeight + implicitFooterHeight + topPadding + bottomPadding + fields.implicitHeight + 8)
    anchors.centerIn: parent
    readonly property bool confirmingDiscard: discardDialog.visible || recipientDialog.visible || mailboxDialog.visible
    readonly property bool editable: preferences.available && !preferences.busy && !mail.syncSettingsBusy
        && !awaitingSave && !lifecycleBlocked
    readonly property string savedDensity: preferences.density
    readonly property string savedPane: preferences.readingPane
    readonly property int savedUndoSendSeconds: preferences.undoSendSeconds
    readonly property bool savedAttachmentReminders: preferences.attachmentReminders
    readonly property var savedCalendar: calendarChoices(preferences.calendarPreferences)
    readonly property var calendars: Array.from(preferences.calendarDestinations
        || [{id: "local", name: qsTr("On this computer")}]).map(item => ({
            id: item.id, name: item.name.replace(/</g, "＜")
        }))
    readonly property var selectedCalendar: calendars.find(item => item.id === draftCalendar.destination)
    onVisibleChanged: preferences.setCalendarChoicesActive?.(visible)
    onClosed: {
        recipientDialog.close();
        mailboxDialog.close();
    }
    onSavedDensityChanged: Qt.callLater(refreshChoices)
    onSavedPaneChanged: Qt.callLater(refreshChoices)
    onSavedUndoSendSecondsChanged: Qt.callLater(refreshChoices)
    onSavedAttachmentRemindersChanged: Qt.callLater(refreshChoices)
    onSavedCalendarChanged: Qt.callLater(refreshChoices)
    onEditableChanged: if (editable) Qt.callLater(refreshChoices)

    function calendarChoices(settings) {
        const detect = settings?.detect ?? true;
        const destination = settings?.destination || "local";
        return {detect, destination, suggest: settings?.suggest ?? true, changes: settings?.changes ?? true,
            automatic: detect && destination === "local" && settings?.automatic === true};
    }

    function editCalendar(key, value) {
        if (!editable)
            return;
        const next = Object.assign({}, draftCalendar);
        next[key] = value;
        draftCalendar = calendarChoices(next);
        senderError = "";
    }

    function refreshChoices() {
        if (!visible || !editable)
            return;
        // Preserve pending edits across a reconnect. Untouched fields should
        // follow any changes made while this dialog was open.
        if (draftDensity === originalDensity)
            draftDensity = preferences.density;
        if (draftReadingPane === originalReadingPane)
            draftReadingPane = preferences.readingPane;
        if (draftUndoSendSeconds === originalUndoSendSeconds)
            draftUndoSendSeconds = savedUndoSendSeconds;
        if (draftAttachmentReminders === originalAttachmentReminders)
            draftAttachmentReminders = savedAttachmentReminders;
        const next = Object.assign({}, savedCalendar);
        for (const key of Object.keys(draftCalendar)) {
            if (draftCalendar[key] !== originalCalendar[key])
                next[key] = draftCalendar[key];
        }
        draftCalendar = calendarChoices(next);
        originalCalendar = savedCalendar;
        originalDensity = preferences.density;
        originalReadingPane = preferences.readingPane;
        originalUndoSendSeconds = savedUndoSendSeconds;
        originalAttachmentReminders = savedAttachmentReminders;
    }

    function showPreferences() {
        if (visible || !editable)
            return;
        originalDensity = preferences.density || "comfortable";
        draftDensity = originalDensity;
        originalReadingPane = preferences.readingPane || "right";
        draftReadingPane = originalReadingPane;
        originalUndoSendSeconds = savedUndoSendSeconds;
        draftUndoSendSeconds = originalUndoSendSeconds;
        originalAttachmentReminders = savedAttachmentReminders;
        draftAttachmentReminders = originalAttachmentReminders;
        originalCalendar = savedCalendar;
        draftCalendar = originalCalendar;
        senderChanges = {};
        conversationChanges = {};
        syncPanel.reset(preferredProfileId);
        signaturePanel.reset(preferredProfileId);
        tabs.currentIndex = 0;
        senderError = "";
        awaitingSave = false;
        open();
        const viewport = scroll.contentItem as Flickable;
        if (viewport) viewport.contentY = viewport.originY;
    }

    function requestClose() {
        if (preferences.busy || awaitingSave || lifecycleBlocked || confirmingDiscard)
            return;
        if (dirty)
            discardDialog.open();
        else
            close();
    }

    function groupMessages(profile, checked) {
        const changes = Object.assign({}, conversationChanges);
        if (profile.conversationView === checked)
            delete changes[profile.draftScope];
        else
            changes[profile.draftScope] = checked;
        conversationChanges = changes;
        senderError = "";
    }

    function chooseDefault(profile, id) {
        const edits = Object.assign({}, senderChanges);
        if (id === (profile.defaultIdentityId || ""))
            delete edits[profile.draftScope];
        else
            edits[profile.draftScope] = id;
        senderChanges = edits;
        senderError = "";
    }

    function saveNext() {
        const scope = Object.keys(senderChanges)[0];
        if (scope) {
            const profile = accounts.find(item => item.draftScope === scope);
            const identityId = senderChanges[scope];
            if (!mail.available || profile?.identityState !== "ready"
                    || (identityId && !Array.from(profile.identities).some(item => item.id === identityId))) {
                awaitingSave = false;
                senderError = qsTr("The account or address changed. Review your choices or reopen Preferences.");
                return;
            }
            savingScope = scope;
            mail.requestDraft("defaultIdentity", scope, {identityId});
        } else if (signaturePanel.changes.length) {
            if (!mail.available || signaturePanel.problem) {
                awaitingSave = false;
                tabs.currentIndex = 2;
                senderError = signaturePanel.problem || qsTr("Check account access before saving signatures.");
                return;
            }
            const edit = signaturePanel.changes[0];
            savingSignature = edit;
            mail.requestDraft("signature", edit.scope, {identityId: edit.identityId, signature: edit.signature});
        } else if (syncPanel.dirty) {
            const key = Object.keys(syncPanel.changes)[0];
            const profile = syncPanel.accounts.find(item => item.draftScope === key);
            if (!mail.available || !profile?.backgroundEnabled) {
                awaitingSave = false;
                tabs.currentIndex = 1;
                senderError = qsTr("Background access changed. Reopen Preferences and review your accounts.");
                return;
            }
            if (!syncPanel.loaded(profile)) {
                awaitingSave = false;
                tabs.currentIndex = 1;
                syncPanel.selectedScope = key;
                return;
            }
            const edit = syncPanel.changes[key];
            savingSyncScope = key;
            mail.saveSyncSettings(profile.profileId, edit.syncInterval, edit.allowMetered, edit.pauseOnBattery,
                edit.notificationsEnabled, edit.notificationPreview);
        } else if (calendarChanged) {
            if ((!selectedCalendar && draftCalendar.destination !== originalCalendar.destination)
                    || !preferences.saveCalendarPreferences?.(draftCalendar)) {
                awaitingSave = false;
                tabs.currentIndex = 3;
                senderError = qsTr("Calendar preferences could not be saved. Check the destination and try again.");
                return;
            }
            originalCalendar = draftCalendar;
            saveNext();
        } else if (generalChanged) {
            const scopes = Object.keys(conversationChanges);
            if (scopes.some(key => !conversationAccounts.some(profile => profile.draftScope === key))) {
                awaitingSave = false;
                tabs.currentIndex = 0;
                senderError = qsTr("An account changed. Reopen Preferences to review your conversation settings.");
                return;
            }
            preferences.save(draftDensity, draftReadingPane, conversationChanges, draftUndoSendSeconds,
                draftAttachmentReminders);
        } else {
            awaitingSave = false;
            close();
        }
    }

    Connections {
        target: root.mail
        function onSyncSettingsSaved() {
            if (!root.savingSyncScope || !root.awaitingSave)
                return;
            syncPanel.forget(root.savingSyncScope);
            root.savingSyncScope = "";
            root.saveNext();
        }
        function onSyncSettingsSaveFailed() {
            if (!root.savingSyncScope || !root.awaitingSave)
                return;
            tabs.currentIndex = 1;
            syncPanel.selectedScope = root.savingSyncScope;
            root.savingSyncScope = "";
            root.senderError = root.mail.syncSettingsError || qsTr("Background sync settings could not be saved.");
            root.awaitingSave = false;
        }
        function onDraftFinished(operation, scope, result, error) {
            if (operation === "signature" && scope === root.savingSignature?.scope && root.awaitingSave) {
                const edit = root.savingSignature;
                root.savingSignature = null;
                if (error) {
                    tabs.currentIndex = 2;
                    signaturePanel.selectedScope = edit.scope;
                    signaturePanel.selectedIdentity = edit.identityId;
                    root.senderError = error;
                    root.awaitingSave = false;
                    return;
                }
                signaturePanel.changes = signaturePanel.changes.slice(1);
                root.saveNext();
                return;
            }
            if (operation !== "defaultIdentity" || scope !== root.savingScope || !root.awaitingSave)
                return;
            root.savingScope = "";
            if (error) {
                root.senderError = error;
                root.awaitingSave = false;
                return;
            }
            const edits = Object.assign({}, root.senderChanges);
            delete edits[scope];
            root.senderChanges = edits;
            root.saveNext();
        }
    }

    Connections {
        target: root.preferences
        function onSaved() {
            if (root.awaitingSave && !root.savingScope && !root.savingSyncScope && !root.savingSignature) {
                root.awaitingSave = false;
                root.close();
            }
        }
        function onSaveFailed() {
            if (!root.savingScope && !root.savingSyncScope && !root.savingSignature)
                root.awaitingSave = false;
        }
    }

    component CalendarToggle: RowLayout {
        id: row
        required property string option
        required property string label
        property string hint: ""
        Layout.fillWidth: true
        spacing: 12
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: row.label
            wrapMode: Text.Wrap
            color: enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
        }
        ShellSwitch {
            objectName: "emailCalendar-" + row.option
            Accessible.name: row.label
            Accessible.description: row.hint
            checked: root.draftCalendar[row.option]
            onClicked: root.editCalendar(row.option, checked)
        }
    }

    component CalendarHint: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 13
    }

    contentItem: ShellScrollView {
        stableGutter: true
        revealFocus: true
        id: scroll
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            id: fields
            width: scroll.availableWidth
            spacing: ControlMetrics.panelGap + 4

            ShellTabBar {
                id: tabs
                Layout.fillWidth: true
                enabled: root.editable
                ShellTabButton {
                    objectName: "emailGeneralTab"
                    text: qsTr("General")
                }
                ShellTabButton {
                    objectName: "emailBackgroundTab"
                    text: qsTr("Sync")
                    Accessible.name: qsTr("Background sync")
                }
                ShellTabButton {
                    objectName: "emailSignaturesTab"
                    text: qsTr("Signatures")
                }
                ShellTabButton {
                    objectName: "emailCalendarTab"
                    text: qsTr("Calendar")
                }
                onCurrentIndexChanged: {
                    const viewport = scroll.contentItem as Flickable;
                    if (viewport) viewport.contentY = viewport.originY;
                }
            }

            EmailSignaturePreferences {
                id: signaturePanel
                Layout.fillWidth: true
                visible: tabs.currentIndex === 2
                editable: root.editable
                accounts: root.accounts
                onEdited: root.senderError = ""
            }

            EmailSyncPreferences {
                id: syncPanel
                Layout.fillWidth: true
                visible: tabs.currentIndex === 1
                editable: root.editable
                mail: root.mail
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: tabs.currentIndex === 3
                enabled: root.editable
                spacing: 4

                CalendarToggle {
                    option: "detect"
                    label: qsTr("Detect events in emails")
                    hint: detectionHint.text
                }
                CalendarHint {
                    id: detectionHint
                    text: qsTr("Emaild checks messages you open on this device for booking confirmations.")
                }
                CalendarToggle {
                    option: "suggest"
                    label: qsTr("Show event suggestions")
                    enabled: root.draftCalendar.detect
                }
                CalendarToggle {
                    option: "changes"
                    label: qsTr("Detect reservation changes and cancellations")
                    enabled: root.draftCalendar.detect
                }
                Label {
                    id: destinationLabel
                    Layout.fillWidth: true
                    topPadding: 6
                    text: qsTr("Default destination calendar")
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
                ShellComboBox {
                    id: calendarDestination
                    objectName: "emailCalendarDestination"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    implicitHeight: 44
                    Accessible.name: destinationLabel.text
                    Accessible.description: displayText
                    enabled: root.draftCalendar.detect && count > 0
                    textRole: "name"
                    valueRole: "id"
                    model: root.calendars
                    currentValue: root.draftCalendar.destination
                    displayText: root.selectedCalendar?.name || qsTr("Unavailable calendar")
                    onModelChanged: if (popup?.visible) popup.close()
                    onActivated: index => {
                        if (enabled && model[index])
                            root.editCalendar("destination", model[index].id);
                    }
                }
                CalendarHint {
                    objectName: "emailCalendarMissing"
                    visible: !root.selectedCalendar
                    text: qsTr("This calendar is unavailable. Reconnect the account or choose another calendar.")
                    color: ShellTheme.error
                    Accessible.role: Accessible.AlertMessage
                }
                CalendarToggle {
                    option: "automatic"
                    label: qsTr("Automatically add confirmed events")
                    enabled: root.draftCalendar.detect && root.selectedCalendar?.id === "local"
                    hint: automaticHint.text
                }
                CalendarHint {
                    id: automaticHint
                    objectName: "emailCalendarAutomationHint"
                    text: root.draftCalendar.destination === "local"
                        ? qsTr("When you open a clear confirmation with a booking reference, Emaild can add a future event if your local calendar is free. Changes, cancellations and replies always need your approval.")
                        : qsTr("Review each event before saving it to a connected calendar. Automatic additions are available only on this computer.")
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: tabs.currentIndex === 0 && root.conversationAccounts.length > 0
                spacing: 5
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Group messages by conversation")
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Show related messages together, including synced replies from Sent. Search still lists individual matches.")
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 13
                }
                Repeater {
                    model: root.conversationAccounts
                    delegate: RowLayout {
                        id: account
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: account.modelData.accountName
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: ShellTheme.onSurface
                        }
                        ShellSwitch {
                            objectName: "emailConversation-" + account.index
                            Accessible.name: qsTr("Group conversations for %1").arg(account.modelData.accountName)
                            enabled: root.editable
                            checked: root.conversationChanges[account.modelData.draftScope] ?? account.modelData.conversationView
                            onClicked: root.groupMessages(account.modelData, checked)
                        }
                    }
                }
            }

            Label {
                visible: tabs.currentIndex === 0
                Layout.fillWidth: true
                text: qsTr("Message list density")
                color: ShellTheme.onSurface
            }
            ShellComboBox {
                objectName: "emailDensity"
                visible: tabs.currentIndex === 0
                Layout.fillWidth: true
                implicitHeight: 44
                model: [qsTr("Comfortable"), qsTr("Compact")]
                currentIndex: Math.max(0, root.densityIds.indexOf(root.draftDensity))
                enabled: root.editable
                Accessible.name: qsTr("Message list density")
                onActivated: root.draftDensity = root.densityIds[currentIndex]
            }

            Label {
                visible: tabs.currentIndex === 0
                Layout.fillWidth: true
                text: qsTr("Reading pane")
                color: ShellTheme.onSurface
            }
            ShellComboBox {
                objectName: "emailReadingPane"
                visible: tabs.currentIndex === 0
                Layout.fillWidth: true
                implicitHeight: 44
                model: [qsTr("Show beside the message list"), qsTr("Open messages separately")]
                currentIndex: Math.max(0, root.readingPaneIds.indexOf(root.draftReadingPane))
                enabled: root.editable
                Accessible.name: qsTr("Reading pane")
                onActivated: root.draftReadingPane = root.readingPaneIds[currentIndex]
            }

            Rectangle {
                Layout.fillWidth: true
                visible: tabs.currentIndex === 0
                implicitHeight: explanation.implicitHeight + 28
                radius: ControlMetrics.fieldRadius
                color: ShellTheme.infoContainer
                border.color: ShellTheme.infoOutline

                Label {
                    id: explanation
                    anchors.fill: parent
                    anchors.margins: 14
                    text: qsTr("Compact hides message previews. In a narrow window, messages always open on their own page.")
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    color: ShellTheme.infoContainerForeground
                    font.pixelSize: 12
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: tabs.currentIndex === 0 && root.accounts.length > 0
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Default From address")
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Replies use the matching verified address when possible. New messages and forwards use your default.")
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 13
                }
                Repeater {
                    model: root.accounts
                    delegate: ColumnLayout {
                        id: entry
                        required property var modelData
                        required property int index
                        readonly property bool ready: modelData.identityState === "ready" && !!modelData.identities?.length
                        Layout.fillWidth: true
                        spacing: 4
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            topPadding: 6
                            text: entry.modelData.accountName
                            elide: Text.ElideMiddle
                            textFormat: Text.PlainText
                            color: ShellTheme.onSurface
                        }
                        EmailIdentityBox {
                            id: sender
                            objectName: "emailDefaultIdentity-" + entry.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            implicitHeight: 42
                            visible: entry.ready && !sender.singleSender
                            enabled: root.editable
                            offerAutomatic: true
                            profile: entry.modelData
                            identityId: root.senderChanges[profile.draftScope] ?? profile.defaultIdentityId ?? ""
                            Accessible.name: qsTr("Default From address for %1").arg(entry.modelData.accountName)
                            onChosen: id => root.chooseDefault(entry.modelData, id)
                        }
                        Label {
                            objectName: "emailDefaultIdentityInfo-" + entry.index
                            Layout.fillWidth: true
                            visible: !entry.ready || sender.singleSender
                            textFormat: Text.PlainText
                            text: sender.verificationHelp || (entry.ready
                                ? (sender.smtp ? qsTr("Outgoing address · %1") : qsTr("Primary address · %1")).arg(entry.modelData.identities[0].address)
                                : entry.modelData.identityState === "ready"
                                ? qsTr("No verified From addresses are available.")
                                : qsTr("Sync this account to check its verified addresses."))
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                            color: ShellTheme.onSurfaceMuted
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: tabs.currentIndex === 0
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 16
                    Label {
                        text: qsTr("Undo Send")
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                    }
                    ShellComboBox {
                        id: undoSeconds
                        objectName: "emailUndoSendSeconds"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        implicitHeight: 44
                        enabled: root.editable
                        Accessible.name: qsTr("Undo Send delay")
                        Accessible.description: undoHint.text
                        model: [qsTr("Off"), qsTr("5 seconds"), qsTr("10 seconds"),
                                qsTr("20 seconds"), qsTr("30 seconds")]
                        currentIndex: root.undoSendOptions.indexOf(root.draftUndoSendSeconds)
                        onActivated: index => {
                            if (root.editable && index >= 0 && index < root.undoSendOptions.length)
                                root.draftUndoSendSeconds = root.undoSendOptions[index];
                        }
                    }
                }
                Label {
                    id: undoHint
                    objectName: "emailUndoSendHint"
                    Layout.fillWidth: true
                    text: root.draftUndoSendSeconds
                        ? qsTr("Emaild waits before sending to your provider. During the countdown, choose Undo to return the message to Local drafts.")
                        : qsTr("Emaild sends immediately after you confirm. Undo is unavailable.")
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 13
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: tabs.currentIndex === 0
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 16
                    Label {
                        id: reminderLabel
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: qsTr("Missing attachment reminders")
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurface
                    }
                    ShellSwitch {
                        objectName: "emailAttachmentReminders"
                        Accessible.name: reminderLabel.text
                        Accessible.description: reminderHint.text
                        enabled: root.editable
                        checked: root.draftAttachmentReminders
                        onClicked: root.draftAttachmentReminders = checked
                    }
                }
                Label {
                    id: reminderHint
                    objectName: "emailAttachmentReminderHint"
                    Layout.fillWidth: true
                    text: qsTr("During review, Emaild checks locally for English phrases about attachments. It skips quoted messages and signatures.")
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 13
                }
            }

            EmailButton {
                objectName: "emailMailboxOptions"
                Layout.fillWidth: true
                text: qsTr("Mailbox options…")
                visible: tabs.currentIndex === 0 && mailboxDialog.accounts.length > 0 && !!root.mail.requestMailboxOptions
                enabled: root.editable && root.mail.available && !root.dirty && !mailboxDialog.busy
                Accessible.description: root.dirty ? qsTr("Save preferences before opening mailbox options.")
                    : qsTr("Account color, folder names, notifications and offline cache")
                onClicked: mailboxDialog.show(root.preferredProfileId)
            }
            EmailButton {
                objectName: "emailRecipientManage"
                Layout.fillWidth: true
                text: qsTr("Recipient suggestions…")
                visible: tabs.currentIndex === 0 && recipientDialog.accounts.length > 0
                enabled: root.editable && root.mail.available
                onClicked: recipientDialog.show(root.preferredProfileId)
            }
        }
    }

    EmailMailboxOptions {
        id: mailboxDialog
        parent: root.parent
        mail: root.mail
        lifecycleBlocked: root.lifecycleBlocked
    }

    EmailRecipientPreferences {
        id: recipientDialog
        contactBook: root.contactBook
        parent: root.parent
        mail: root.mail
        lifecycleBlocked: root.lifecycleBlocked
    }

    footer: ColumnLayout {
        Label {
            objectName: "emailPreferencesError"
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            visible: text.length > 0
            text: root.senderError || signaturePanel.problem || root.preferences.errorMessage || (!root.preferences.available
                ? qsTr("Preferences are unavailable. Your choices have not been saved.")
                : syncPanel.waiting && (tabs.currentIndex !== 1 || syncPanel.waiting !== syncPanel.profile)
                    ? qsTr("Retry loading %1 in Sync before saving.").arg(syncPanel.waiting.accountName) : "")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 4
            elide: Text.ElideRight
            color: ShellTheme.error
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            Item { Layout.fillWidth: true }
            EmailButton {
                objectName: "emailPreferencesCancel"
                text: qsTr("Cancel")
                enabled: !root.preferences.busy && !root.awaitingSave && !root.lifecycleBlocked
                onClicked: root.requestClose()
            }
            EmailButton {
                objectName: "emailPreferencesSave"
                text: root.awaitingSave ? qsTr("Saving…") : qsTr("Save")
                highlighted: true
                enabled: root.editable && root.dirty && !syncPanel.waiting && !signaturePanel.problem && !mailboxDialog.visible
                onClicked: {
                    root.inputMethod.commit();
                    if (signaturePanel.problem)
                        return;
                    root.awaitingSave = true;
                    root.senderError = "";
                    root.saveNext();
                }
            }
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible && !root.lifecycleBlocked && !root.confirmingDiscard
            && !signaturePanel.popupOpen && !undoSeconds.popup.visible && !calendarDestination.popup.visible
        onActivated: root.requestClose()
    }

    ShellAppDialog {
        id: discardDialog
        objectName: "emailDiscardPreferences"
        parent: root.parent
        anchors.centerIn: parent
        width: Math.min(360, parent.width - 24)
        title: qsTr("Discard preference changes?")
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: if (!root.lifecycleBlocked && !root.awaitingSave) root.close()
    }
}
