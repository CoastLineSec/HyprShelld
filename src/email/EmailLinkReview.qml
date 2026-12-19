pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: root
    objectName: "emailLinkReview"

    required property var owner
    required property string messageId
    required property string messageKey
    required property var links
    // Replacing even one destination invalidates the review in progress.
    readonly property string currentKey: messageKey && messageId && links.length
        ? JSON.stringify([messageKey, messageId, links]) : ""
    property string reviewedKey: ""
    property Item origin
    property int index: 0
    property bool failed: false
    readonly property var link: visible && reviewedKey === currentKey ? links[index] || {} : ({})

    anchors.centerIn: parent
    parent: Overlay.overlay
    width: Math.min(540, parent ? parent.width - 24 : 540)
    height: Math.min(parent ? parent.height - 24 : 540,
        implicitHeaderHeight + topPadding + bottomPadding + actions.implicitHeight
        + details.implicitHeight + (navigation.visible ? navigation.implicitHeight + 14 : 0) + 22)
    modal: true
    focus: true
    title: qsTr("Review link")
    closePolicy: Popup.CloseOnEscape
    onCurrentKeyChanged: if (visible && reviewedKey !== currentKey) close()
    onOpened: cancel.forceActiveFocus(Qt.TabFocusReason)
    onClosed: {
        if (reviewedKey === currentKey && origin?.visible && origin.enabled)
            origin.forceActiveFocus(Qt.TabFocusReason);
        origin = null;
        reviewedKey = "";
        failed = false;
        index = 0;
    }

    function show(source) {
        if (visible || !currentKey)
            return;
        origin = source;
        reviewedKey = currentKey;
        open();
        resetScroll();
    }

    function resetScroll() {
        const area = scroll.contentItem as Flickable;
        if (area)
            area.contentY = area.originY;
    }

    function select(nextIndex) {
        if (!visible || nextIndex < 0 || nextIndex >= links.length)
            return;
        index = nextIndex;
        failed = false;
        resetScroll();
    }

    component Line: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.onSurface
    }
    component Action: EmailButton {
        implicitWidth: contentItem.implicitWidth + 2 * horizontalPadding + 2
        horizontalPadding: 13
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
    }

    contentItem: ColumnLayout {
        spacing: 14
        Keys.onPressed: event => {
            const area = scroll.contentItem as Flickable;
            if (!area)
                return;
            const last = area.originY + Math.max(0, area.contentHeight - area.height);
            switch (event.key) {
            case Qt.Key_PageUp: area.contentY = Math.max(area.originY, area.contentY - area.height); break;
            case Qt.Key_PageDown: area.contentY = Math.min(last, area.contentY + area.height); break;
            case Qt.Key_Home: area.contentY = area.originY; break;
            case Qt.Key_End: area.contentY = last; break;
            case Qt.Key_Left: root.select(root.index - 1); break;
            case Qt.Key_Right: root.select(root.index + 1); break;
            default: return;
            }
            event.accepted = true;
        }
        RowLayout {
            id: navigation
            Layout.fillWidth: true
            visible: root.links.length > 1
            Line {
                objectName: "emailLinkPosition"
                text: qsTr("Link %1 of %2").arg(root.index + 1).arg(root.links.length)
                color: ShellTheme.onSurfaceMuted
                font.weight: Font.DemiBold
            }
            Action {
                objectName: "emailLinkPrevious"
                implicitHeight: 34
                text: qsTr("Previous")
                enabled: root.index > 0
                Accessible.description: qsTr("Left arrow")
                onClicked: root.select(root.index - 1)
            }
            Action {
                objectName: "emailLinkNext"
                implicitHeight: 34
                text: qsTr("Next")
                enabled: root.index + 1 < root.links.length
                Accessible.description: qsTr("Right arrow")
                onClicked: root.select(root.index + 1)
            }
        }
        ShellScrollView {
            id: scroll
            objectName: "emailLinkScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            contentWidth: availableWidth
            stableGutter: true
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                id: details
                width: scroll.availableWidth
                spacing: 7
                Line {
                    text: qsTr("Destination host")
                    color: ShellTheme.onSurfaceMuted
                    font.weight: Font.Medium
                }
                Line {
                    objectName: "emailLinkHost"
                    text: root.link.host || qsTr("Unknown host")
                    wrapMode: Text.WrapAnywhere
                    font.pixelSize: ControlMetrics.precise ? 19 : 22
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Rectangle {
                    Layout.topMargin: 4
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !!warning.text
                    implicitHeight: warning.implicitHeight + 22
                    radius: ControlMetrics.fieldRadius
                    color: ShellTheme.warningContainer
                    border.color: ShellTheme.warningOutline
                    Label {
                        id: warning
                        objectName: "emailLinkWarning"
                        anchors.fill: parent
                        anchors.margins: 11
                        text: root.link.warning || (root.link.canOpen === false ? qsTr("Emaild cannot open this link.") : "")
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        color: ShellTheme.warningContainerForeground
                    }
                }
                Line {
                    Layout.topMargin: 8
                    text: qsTr("Shown in the message")
                    color: ShellTheme.onSurfaceMuted
                    font.weight: Font.Medium
                }
                Line {
                    objectName: "emailLinkLabel"
                    text: root.link.label || qsTr("No link text")
                    font.pixelSize: 14
                }
                Line {
                    Layout.topMargin: 8
                    text: qsTr("Full destination")
                    color: ShellTheme.onSurfaceMuted
                    font.weight: Font.Medium
                }
                Line {
                    objectName: "emailLinkDestination"
                    text: root.link.url || ""
                    wrapMode: Text.WrapAnywhere
                    font.pixelSize: 14
                }
            }
        }
        ColumnLayout {
            id: actions
            Layout.fillWidth: true
            spacing: 12
            Line {
                objectName: "emailLinkDisclosure"
                color: ShellTheme.onSurfaceMuted
                text: qsTr("Opening a link in your browser can tell the sender that you read this message.")
            }
            Line {
                objectName: "emailLinkError"
                visible: root.failed
                color: ShellTheme.error
                text: qsTr("Could not open the link. Check your default browser and try again.")
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Action {
                    id: cancel
                    objectName: "emailLinkCancel"
                    text: qsTr("Close")
                    onClicked: root.close()
                }
                Action {
                    objectName: "emailLinkOpen"
                    text: qsTr("Open in browser")
                    enabled: root.link.canOpen === true && !root.link.warning && !!root.link.url && !!root.link.host
                        && !!root.owner.openMessageLink
                    onClicked: {
                        if (root.owner.openMessageLink(root.messageId, root.index, root.link.url))
                            root.close();
                        else
                            root.failed = true;
                    }
                }
            }
        }
    }
}
