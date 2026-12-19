pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root

    property bool htmlAvailable: false
    property var contactBook: null
    required property var mail
    required property var profiles
    required property bool lifecycleBlocked
    readonly property var preview: mail.messagePreview
    readonly property var fields: preview.fields
    readonly property var files: Array.from(preview.store.items)
    readonly property var accounts: profiles.filter(profile => !!profile.draftScope)
    readonly property int destination: accounts.findIndex(profile => profile.draftScope === scope)
    readonly property var account: accounts[destination] || null
    readonly property bool ready: !preview.loading && !preview.error && fields.plainBody !== undefined
    readonly property bool busy: saving || attachmentSaver.busy
    readonly property bool narrow: width < 600
    property string scope: ""
    property string failure: ""
    property bool saving: false
    property Item lastFile
    signal imported(string profileId, var draft)

    objectName: "emailMessagePreview"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(preview.error ? 460 : 764, parent ? parent.width - 28 : 764)
    height: Math.min(preview.error ? 210 : 680, parent ? parent.height - 28 : 680)
    modal: true
    focus: true
    closePolicy: busy || viewer.visible || review.visible ? Popup.NoAutoClose : Popup.CloseOnEscape
    title: preview.error ? qsTr("Can’t open message") : qsTr("Message preview")
    onOpened: closeButton.forceActiveFocus(Qt.TabFocusReason)
    onClosed: preview.clear()

    function showFile(file: url, initialScope: string) {
        scope = initialScope;
        preview.openMessage(file);
        open();
    }

    Connections {
        target: root.mail
        function onDraftFinished(operation, scope, result, error) {
            if (operation !== "import" || !root.saving || scope !== root.scope)
                return;
            root.saving = false;
            if (error || root.lifecycleBlocked || root.destination < 0 || !root.mail.available) {
                if (!error)
                    root.mail.attachmentStore.clear();
                root.failure = error || qsTr("Account access changed. Check local drafts before trying again.");
                return;
            }
            root.imported(root.account.profileId, result);
            root.close();
        }
    }

    component Detail: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
        visible: !!text
    }

    component Action: EmailButton {
        implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding + 2
        implicitHeight: root.narrow ? 38 : 42
    }

    contentItem: ColumnLayout {
        spacing: root.narrow ? 8 : 12
        Detail {
            objectName: "emailMessageProblem"
            visible: !root.ready
            Layout.fillHeight: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: root.preview.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            text: root.preview.loading ? qsTr("Opening message…") : root.preview.error
        }

        ShellScrollView {
            id: scroll
            objectName: "emailMessageScroll"
            visible: root.ready
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            clip: true
            stableGutter: true
            revealFocus: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 10
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Rectangle {
                        implicitWidth: root.narrow ? 38 : 46
                        implicitHeight: implicitWidth
                        radius: ControlMetrics.fluid ? width / 2 : ControlMetrics.menuRadius
                        color: ShellTheme.primaryContainer
                        EmailIcon {
                            anchors.centerIn: parent
                            implicitWidth: 23
                            implicitHeight: 23
                            color: ShellTheme.primaryContainerForeground
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 4
                        Detail {
                            objectName: "emailMessageSubject"
                            text: root.fields.subject || qsTr("(No subject)")
                            font.pixelSize: root.narrow || ControlMetrics.precise ? 19 : 23
                            font.weight: Font.DemiBold
                            color: ShellTheme.onSurface
                            Accessible.role: Accessible.Heading
                        }
                        Detail {
                            text: root.fields.from ? qsTr("From  %1").arg(root.fields.from) : qsTr("No sender specified")
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    visible: !!root.fields.to || !!root.fields.cc
                    Detail { text: root.fields.to ? qsTr("To  %1").arg(root.fields.to) : "" }
                    Detail { text: root.fields.cc ? qsTr("Cc  %1").arg(root.fields.cc) : "" }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: ShellTheme.outline
                }
                Detail {
                    text: root.preview.warning
                    color: ShellTheme.accentText
                }
                EmailButton {
                    id: reviewButton
                    objectName: "emailPreviewLinks"
                    visible: review.links.length > 0
                    enabled: !root.busy && !root.lifecycleBlocked
                    text: qsTr("Review links (%1)").arg(review.links.length)
                    Accessible.description: qsTr("Check destinations before opening a browser")
                    Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
                    Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
                    onClicked: review.show(reviewButton)
                }
                EmailFormattedBody {
                    id: formatted
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    rendererAvailable: root.htmlAvailable
                    viewport: scroll.contentItem as Flickable
                    fragment: root.visible && root.ready && !root.lifecycleBlocked ? root.fields.htmlText || "" : ""
                }
                Detail {
                    objectName: "emailMessageBody"
                    visible: !formatted.showing
                    text: root.fields.plainBody || qsTr("(Empty message)")
                    color: root.fields.plainBody ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                    font.pixelSize: 15
                    lineHeight: 1.25
                    topPadding: 4
                    bottomPadding: 8
                }
                Detail {
                    text: root.fields.truncated && !formatted.showing ? qsTr("Preview shortened. The draft will include the full text.") : ""
                }
                Detail {
                    text: root.files.length ? qsTr("Attachments (%1)").arg(root.files.length) : ""
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                }
                Detail {
                    objectName: "emailMessageAttachmentWarnings"
                    text: root.files.filter(file => !!file.warning).map(file => file.name + " · " + file.warning).join("\n")
                    color: ShellTheme.warning
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: root.narrow || root.files.length === 1 ? 1 : 2
                    columnSpacing: 8
                    rowSpacing: 8
                    visible: root.files.length > 0
                    Repeater {
                        model: root.files
                        delegate: EmailButton {
                            id: file
                            required property int index
                            required property var modelData
                            objectName: "emailMessageFile_" + index
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.minimumWidth: 0
                            implicitHeight: 48
                            enabled: !root.busy && !root.lifecycleBlocked
                            Accessible.name: qsTr("Preview %1").arg(modelData.name)
                            Accessible.description: modelData.warning || ""
                            onClicked: {
                                root.lastFile = file;
                                viewer.showFile(modelData);
                            }
                            contentItem: RowLayout {
                                spacing: 8
                                EmailIcon {
                                    name: file.modelData.warning ? "junk" : "attachment"
                                    color: file.modelData.warning ? ShellTheme.warning : ShellTheme.accentText
                                }
                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: file.modelData.name
                                    textFormat: Text.PlainText
                                    elide: Text.ElideMiddle
                                    color: ShellTheme.onSurface
                                }
                                Label {
                                    text: Qt.locale().formattedDataSize(file.modelData.size, 1)
                                    color: ShellTheme.onSurfaceMuted
                                    font.pixelSize: 12
                                }
                            }
                        }
                    }
                }
            }
        }

        Detail {
            visible: root.ready && !!text
            text: root.failure || (!root.accounts.length || !root.mail.available
                ? qsTr("An active Emaild account is required to import a draft.") : "")
            color: root.failure ? ShellTheme.error : ShellTheme.onSurfaceMuted
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            visible: root.ready
            color: ShellTheme.outline
        }
        GridLayout {
            Layout.fillWidth: true
            columns: root.narrow ? 1 : 2
            rowSpacing: 8
            columnSpacing: 12
            RowLayout {
                visible: root.ready && root.accounts.length > 0
                Layout.fillWidth: true
                Label {
                    text: qsTr("Save to")
                    color: ShellTheme.onSurfaceMuted
                }
                ShellComboBox {
                    objectName: "emailImportAccount"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    implicitHeight: root.narrow ? 38 : 42
                    model: root.accounts.map(profile => profile.accountName)
                    currentIndex: root.destination
                    displayText: root.account?.accountName || qsTr("Choose account")
                    enabled: !root.busy && !root.lifecycleBlocked && root.mail.available
                    Accessible.name: qsTr("Account for local draft")
                    onActivated: index => {
                        root.scope = root.accounts[index].draftScope;
                        root.failure = "";
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: root.narrow || !root.ready || !root.accounts.length
                Layout.columnSpan: root.narrow || (root.ready && root.accounts.length) ? 1 : 2
                spacing: 8
                Item { Layout.fillWidth: true; visible: root.narrow || !root.ready || !root.accounts.length }
                Action {
                    id: closeButton
                    objectName: "emailMessageClose"
                    text: qsTr("Close")
                    enabled: !root.busy
                    onClicked: root.close()
                }
                Action {
                    objectName: "emailImportDraft"
                    text: root.saving ? qsTr("Importing…") : qsTr("Import as draft")
                    visible: root.ready
                    highlighted: true
                    enabled: root.ready && !root.busy && root.destination >= 0
                        && root.mail.available && !root.mail.busy && !root.lifecycleBlocked
                    onClicked: {
                        root.failure = "";
                        root.saving = true;
                        root.mail.requestDraft("import", root.scope, {});
                    }
                }
            }
        }
    }

    EmailLinkReview {
        id: review
        objectName: "emailPreviewLinkReview"
        owner: root.preview
        messageId: root.preview.previewId || ""
        messageKey: root.opened && root.ready && !root.lifecycleBlocked ? messageId : ""
        links: Array.from(root.fields.links || [])
    }
    EmailAttachmentSave {
        id: attachmentSaver
        store: root.preview.store
        locked: root.lifecycleBlocked || root.saving
        onReturnFocus: viewer.focusSave()
    }
    EmailAttachmentViewer {
        id: viewer
        contactBook: root.contactBook
        store: root.preview.store
        saver: attachmentSaver
        onClosed: if (root.lastFile) root.lastFile.forceActiveFocus(Qt.TabFocusReason)
    }
}
