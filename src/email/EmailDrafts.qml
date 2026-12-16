pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: root

    required property var mail
    required property var profile
    required property bool lifecycleBlocked
    required property bool compactRows
    readonly property string scope: profile.draftScope || ""
    readonly property bool available: !!scope && mail.available && !lifecycleBlocked
    readonly property bool editing: editor.active
    readonly property EmailComposer composer: editor.item as EmailComposer
    readonly property bool unsavedChanges: !!composer && composer.unsavedChanges
    property var rows: []
    property bool more: false
    property int offset: 0
    property string pending: ""
    property string error: ""
    property bool refreshQueued: false
    property var session: null
    signal closeRequested()

    function finishAndClose() {
        if (composer)
            composer.finish(true);
    }

    function loadPage(start) {
        if (editing || pending || !available || !visible)
            return;
        error = "";
        offset = start;
        pending = "list";
        mail.requestDraft("list", scope, {offset: start});
    }

    function reload() {
        if (!visible || editing || !available)
            return;
        if (pending) {
            refreshQueued = true;
            return;
        }
        loadPage(0);
    }

    function openDraft(id) {
        if (pending || editing || !available)
            return;
        error = "";
        pending = "get";
        mail.requestDraft("get", scope, {draftId: id});
    }

    function begin(draft) {
        if (editing || !available || pending)
            return;
        if (draft.revision === "0" && mail.attachmentStore)
            mail.attachmentStore.begin(scope, draft.draftId);
        session = {scope: scope, account: profile.accountName, draft: draft};
        editor.active = true;
    }

    onScopeChanged: {
        rows = [];
        more = false;
        offset = 0;
        error = "";
        Qt.callLater(reload);
    }
    onAvailableChanged: if (available) Qt.callLater(reload)
    onVisibleChanged: if (visible) Qt.callLater(reload)
    Component.onCompleted: Qt.callLater(reload)

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onDraftFinished(operation, scope, result, error) {
            if (operation !== root.pending)
                return;
            root.pending = "";
            if (root.refreshQueued || scope !== root.scope || !root.available || !root.visible) {
                if (operation === "get" && root.mail.attachmentStore)
                    root.mail.attachmentStore.clear();
                root.refreshQueued = false;
                root.reload();
                return;
            }
            root.error = error;
            if (error) {
                if (operation === "list") {
                    root.rows = [];
                    root.more = false;
                }
                return;
            }
            if (operation === "get") {
                root.begin(result);
                return;
            }
            root.rows = result.drafts;
            root.more = result.hasMore;
            list.positionViewAtBeginning();
        }
    }

    ShellSectionBackground {
        anchors.fill: parent
        visible: !root.editing
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: ControlMetrics.precise ? 13 : 18
            spacing: ControlMetrics.panelGap + 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label {
                        text: qsTr("Local drafts")
                        color: ShellTheme.onSurface
                        font.pixelSize: ControlMetrics.precise ? 19 : 23
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: root.profile.accountName || ""
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: ShellTheme.onSurfaceMuted
                    }
                }
                EmailButton {
                    id: compose
                    objectName: "emailCompose"
                    highlighted: true
                    text: qsTr("New draft")
                    enabled: root.available && !root.pending
                    onClicked: root.begin({draftId: root.mail.newDraftId(), revision: "0"})
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !!root.error || !root.available
                Label {
                    Layout.fillWidth: true
                    text: root.error || qsTr("Local drafts are unavailable. Check the account and reload its status.")
                    textFormat: Text.PlainText
                    color: ShellTheme.error
                    wrapMode: Text.Wrap
                }
                EmailButton {
                    text: qsTr("Retry")
                    visible: root.available
                    enabled: !root.pending
                    onClicked: root.reload()
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.centerIn: parent
                    width: parent.width
                    visible: !root.rows.length && !root.error && root.available
                    spacing: 12
                    EmailIcon {
                        Layout.alignment: Qt.AlignHCenter
                        name: "drafts"
                        color: ShellTheme.accentText
                        implicitWidth: 36
                        implicitHeight: 36
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: root.pending ? qsTr("Loading drafts…") : qsTr("No local drafts")
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                    }
                }
                ListView {
                    id: list
                    objectName: "emailDraftList"
                    anchors.fill: parent
                    clip: true
                    spacing: ControlMetrics.panelGap
                    model: root.rows
                    enabled: root.available && !root.pending
                    activeFocusOnTab: count > 0
                    keyNavigationEnabled: true
                    boundsBehavior: Flickable.StopAtBounds
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Local drafts")
                    ScrollBar.vertical: ShellScrollBar { id: scroll }
                    Keys.onPressed: event => {
                        if (currentIndex >= 0 && currentIndex < count
                                && [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space].includes(event.key)) {
                            event.accepted = true;
                            root.openDraft(root.rows[currentIndex].draftId);
                        }
                    }
                    delegate: ShellItemDelegate {
                        id: row
                        required property var modelData
                        required property int index
                        objectName: "emailDraftRow-" + index
                        anchors.left: parent ? parent.left : undefined
                        width: Math.max(0, list.width - (scroll.visible ? scroll.implicitWidth + 2 : 0))
                        height: details.implicitHeight + 2 * verticalPadding
                        activeFocusOnTab: false
                        verticalPadding: root.compactRows ? 6 : 12
                        horizontalPadding: 10
                        Accessible.name: [subject.text, recipient.text, stamp.text,
                            modelData.attachmentCount ? qsTr("Attachments: %1").arg(modelData.attachmentCount) : "",
                            modelData.interrupted ? recovered.text : ""].filter(Boolean).join(" · ")
                        onClicked: root.openDraft(modelData.draftId)
                        background: EmailHighlight {
                            selected: false
                            hovered: row.hovered
                            pressed: row.down
                            focused: list.activeFocus && row.ListView.isCurrentItem
                        }
                        contentItem: RowLayout {
                            id: details
                            spacing: 14
                            EmailIcon {
                                name: "drafts"
                                visible: !root.compactRows
                                color: row.modelData.interrupted ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 4
                                Label {
                                    id: subject
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: row.modelData.subject || qsTr("No subject")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: ShellTheme.onSurface
                                    font.pixelSize: 15
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    id: recipient
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: row.modelData.to || qsTr("No recipient")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: ShellTheme.onSurfaceMuted
                                }
                            }
                            RowLayout {
                                visible: !!row.modelData.attachmentCount
                                spacing: 4
                                EmailIcon { name: "attachment" }
                                Label {
                                    id: attachmentLabel
                                    text: row.modelData.attachmentCount ? String(row.modelData.attachmentCount) : ""
                                    color: ShellTheme.onSurfaceMuted
                                    font.pixelSize: 13
                                }
                            }
                            ColumnLayout {
                                spacing: 4
                                Label {
                                    id: stamp
                                    Layout.alignment: Qt.AlignRight
                                    text: ShellTime.formatDateTime(new Date(row.modelData.updatedUtcMs), false)
                                    color: ShellTheme.onSurfaceMuted
                                    font.pixelSize: 12
                                }
                                Label {
                                    id: recovered
                                    Layout.alignment: Qt.AlignRight
                                    visible: !!row.modelData.interrupted
                                    text: qsTr("Recovered")
                                    color: ShellTheme.accentText
                                    font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                }
            }
            RowLayout {
                visible: root.offset > 0 || root.more
                Layout.fillWidth: true
                EmailButton {
                    text: qsTr("Previous")
                    enabled: root.available && !root.pending && root.offset > 0
                    onClicked: root.loadPage(Math.max(0, root.offset - 50))
                }
                Item { Layout.fillWidth: true }
                EmailButton {
                    text: qsTr("Next")
                    enabled: root.available && !root.pending && root.more
                    onClicked: root.loadPage(root.offset + root.rows.length)
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Drafts stay on this device. Sending and mailbox sync are unavailable.")
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
        }
    }

    Loader {
        id: editor
        anchors.fill: parent
        active: false
        focus: active
        sourceComponent: EmailComposer {
            mail: root.mail
            session: root.session
            available: root.available && root.scope === session.scope
            lifecycleBlocked: root.lifecycleBlocked
            onFinished: closeWindow => {
                root.rows = [];
                root.more = false;
                root.offset = 0;
                editor.active = false;
                if (root.mail.attachmentStore)
                    root.mail.attachmentStore.clear();
                root.session = null;
                if (closeWindow)
                    root.closeRequested();
                else {
                    root.reload();
                    compose.forceActiveFocus(Qt.TabFocusReason);
                }
            }
        }
    }
}
