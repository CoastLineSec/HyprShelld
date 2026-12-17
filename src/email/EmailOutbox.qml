pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellSectionBackground {
    id: root

    required property var mail
    required property var profile
    required property bool lifecycleBlocked
    readonly property string scope: profile.draftScope || ""
    readonly property bool active: visible && !!scope && mail.available && !lifecycleBlocked
    readonly property bool small: width < 560 || height < 445
    property string pending: ""
    property bool stale: false
    property var rows: []
    property int offset: 0
    property bool more: false
    property string error: ""
    signal returned()

    objectName: "emailOutbox"

    function reload(start = offset) {
        if (!active || pending)
            return;
        offset = start;
        error = "";
        pending = "outbox";
        mail.requestDraft("outbox", scope, {offset});
    }

    function change(operation, entry) {
        if (!active || pending || !["queued", "user-action", "retryable"].includes(entry.state))
            return;
        if (operation === "retryOutbox" ? entry.canRetry === false : entry.canCancel === false)
            return;
        error = "";
        pending = operation;
        mail.requestDraft(operation, scope, {outboxId: entry.outboxId});
    }

    function reset() {
        stale = !!pending;
        rows = [];
        more = false;
        offset = 0;
        error = "";
        if (active)
            Qt.callLater(reload);
    }

    onScopeChanged: reset()
    onActiveChanged: reset()

    Connections {
        target: root.mail
        ignoreUnknownSignals: true
        function onDraftFinished(operation, scope, result, error) {
            if (!root.pending || root.pending !== operation)
                return;
            root.pending = "";
            if (root.stale || !root.active || scope !== root.scope) {
                root.reset();
                return;
            }
            if (error) {
                root.error = error;
                if (operation === "outbox") {
                    root.rows = [];
                    root.more = false;
                }
            } else if (operation === "cancelOutbox") {
                root.returned();
            } else if (operation === "retryOutbox") {
                root.reload();
            } else if (!result.items.length && root.offset) {
                root.reload(Math.max(0, root.offset - 50));
            } else {
                root.rows = result.items;
                root.more = result.hasMore;
                list.positionViewAtBeginning();
            }
        }
    }

    component Detail: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        elide: Text.ElideRight
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.small ? 12 : ControlMetrics.precise ? 14 : 20
        spacing: root.small ? 8 : 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            EmailIcon {
                name: "outbox"
                color: ShellTheme.accentText
                implicitWidth: 26
                implicitHeight: 26
            }
            Label {
                text: qsTr("Outbox")
                color: ShellTheme.onSurface
                font.pixelSize: ControlMetrics.precise ? 19 : 23
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Detail {
                text: root.profile.accountName || ""
                horizontalAlignment: Text.AlignRight
            }
        }
        Detail {
            text: qsTr("Messages stay on this device. Delivery is disabled. Return a message to drafts to edit it.")
            wrapMode: Text.Wrap
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
        Detail {
            objectName: "emailOutboxError"
            visible: !!text
            text: root.error
            color: ShellTheme.error
            wrapMode: Text.Wrap
        }
        ListView {
            id: list
            objectName: "emailOutboxList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.rows
            enabled: root.active && !root.pending
            activeFocusOnTab: count > 0 || activeFocus
            keyNavigationEnabled: true
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Local Outbox")
            ScrollBar.vertical: ShellScrollBar { id: bar }

            Label {
                anchors.centerIn: parent
                visible: !list.count && !root.error
                text: root.pending ? qsTr("Loading Outbox…") : !root.active ? qsTr("Outbox unavailable")
                    : qsTr("Your Outbox is empty")
                font.pixelSize: 17
                font.weight: Font.Medium
                color: ShellTheme.onSurfaceMuted
            }

            delegate: ColumnLayout {
                id: item
                required property var modelData
                required property int index
                readonly property string entryState: modelData.state
                readonly property bool editable: ["queued", "user-action", "retryable"].includes(entryState)
                width: list.width - bar.implicitWidth - 6
                spacing: root.small ? 6 : 8

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 10
                    spacing: 10
                    Detail {
                        text: item.modelData.subject || qsTr("No subject")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                    }
                    Label {
                        objectName: "emailOutboxState-" + item.index
                        text: item.entryState === "queued" ? qsTr("Pending")
                            : item.entryState === "retryable" ? qsTr("Retry available")
                            : item.entryState === "user-action" ? qsTr("Needs attention")
                            : item.entryState === "unknown" ? qsTr("Status unknown") : qsTr("Read-only")
                        color: item.entryState === "queued" ? ShellTheme.accentText : ShellTheme.error
                        Accessible.name: item.entryState === "queued" ? qsTr("Pending in the local Outbox. Delivery is disabled.") : text
                        font.weight: Font.Medium
                    }
                }
                Detail {
                    text: item.modelData.to ? qsTr("To  %1").arg(item.modelData.to) : qsTr("No To recipients")
                }
                Detail {
                    visible: !!text
                    text: item.modelData.issue || ""
                    wrapMode: Text.Wrap
                    color: ShellTheme.error
                }
                RowLayout {
                    Layout.fillWidth: true
                    EmailIcon { name: "attachment"; visible: item.modelData.attachmentCount > 0 }
                    Detail {
                        text: item.modelData.attachmentCount || ""
                        Accessible.name: qsTr("Attachments (%1)").arg(item.modelData.attachmentCount)
                    }
                    EmailButton {
                        objectName: "emailOutboxRetry-" + item.index
                        visible: item.editable && item.modelData.canRetry !== false
                        implicitHeight: root.small ? 34 : 38
                        text: item.entryState === "queued" ? qsTr("Recheck") : qsTr("Retry")
                        Accessible.description: qsTr("Check the saved message again without sending.")
                        onClicked: root.change("retryOutbox", item.modelData)
                    }
                    EmailButton {
                        objectName: "emailOutboxCancel-" + item.index
                        visible: item.editable && item.modelData.canCancel !== false
                        implicitHeight: root.small ? 34 : 38
                        text: qsTr("Return to drafts")
                        Accessible.description: qsTr("Cancel this entry and keep its attachments.")
                        onClicked: root.change("cancelOutbox", item.modelData)
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    implicitHeight: 1
                    color: ShellTheme.outline
                }
            }
        }
        RowLayout {
            visible: root.offset > 0 || root.more
            enabled: root.active && !root.pending
            Layout.fillWidth: true
            EmailButton {
                objectName: "emailOutboxPrevious"
                text: qsTr("Previous")
                enabled: root.offset > 0
                onClicked: root.reload(Math.max(0, root.offset - 50))
            }
            Item { Layout.fillWidth: true }
            EmailButton {
                objectName: "emailOutboxNext"
                text: qsTr("Next")
                enabled: root.more
                onClicked: root.reload(root.offset + root.rows.length)
            }
        }
    }
}
