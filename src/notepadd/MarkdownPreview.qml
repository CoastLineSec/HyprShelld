pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: pane
    required property var page
    required property var tabs
    required property bool below
    readonly property var source: page?.viewport ?? null
    readonly property bool dark: !ShellTheme.isLight
    readonly property bool dialogOpen: confirmLink.visible
    property bool syncing: false
    property string error: ""
    signal dismiss()
    signal zoomRequested(int step)
    signal restoreFocus()

    function refresh() {
        delay.stop();
        if (!page || page.note !== tabs.current) {
            output.clear();
            return;
        }
        const data = tabs.markdownPreview(dark);
        error = data.error;
        output.text = data.html;
        Qt.callLater(fromEditor);
    }

    // Markup can collapse many lines into one paragraph. Link the scroll
    // ranges, keeping both ends reachable without moving the editor cursor.
    function move(from, to) {
        if (syncing || !from || !to || to.moving)
            return;
        const range = from.contentHeight - from.height;
        if (range <= 0)
            return;
        const progress = Math.max(0, Math.min(1, (from.contentY - from.originY) / range));
        syncing = true;
        to.contentY = to.originY + progress * Math.max(0, to.contentHeight - to.height);
        syncing = false;
    }

    function fromEditor() { move(source, view); }

    Component.onCompleted: refresh()
    onPageChanged: {
        output.clear();
        Qt.callLater(refresh);
    }
    onDarkChanged: delay.restart()
    Timer { id: delay; interval: 180; onTriggered: pane.refresh() }
    Connections {
        target: pane.page?.note ?? null
        function onTextChanged() { delay.restart(); }
    }
    Connections {
        target: pane.source
        function onContentYChanged() { pane.fromEditor(); }
        function onContentHeightChanged() { Qt.callLater(pane.fromEditor); }
    }

    Rectangle {
        color: ShellTheme.outline
        width: pane.below ? parent.width : 1
        height: pane.below ? 1 : parent.height
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 6
        anchors.topMargin: 4
        spacing: 2
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                text: qsTr("Markdown preview")
                elide: Text.ElideRight
            }
            ShellToolButton {
                objectName: "closeMarkdown"
                text: "×"
                font.pixelSize: 18
                Accessible.name: qsTr("Close Markdown preview (F8)")
                Layout.preferredHeight: 28
                onClicked: pane.dismiss()
            }
        }
        Flickable {
            id: view
            objectName: "markdownScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentHeight: Math.max(height, output.contentHeight + 20)
            contentWidth: Math.max(width, output.contentWidth + 18)
            onContentYChanged: if (moving || vertical.pressed) pane.move(view, pane.source)
            onContentHeightChanged: Qt.callLater(pane.fromEditor)
            ScrollBar.vertical: ShellScrollBar { id: vertical }
            ScrollBar.horizontal: ShellScrollBar {}
            TextEdit {
                id: output
                objectName: "markdownContent"
                visible: !pane.error && !!text
                x: 4
                y: 4
                width: Math.max(1, view.width - 18)
                readOnly: true
                selectByMouse: true
                textFormat: TextEdit.RichText
                wrapMode: TextEdit.Wrap
                color: ShellTheme.onSurface
                selectionColor: ShellTheme.primary
                selectedTextColor: ShellTheme.primaryForeground
                font.family: pane.page?.families.includes(pane.tabs.regularAppearance.family)
                    ? pane.tabs.regularAppearance.family : ShellTheme.fontFamily
                font.pixelSize: Math.round(pane.tabs.regularAppearance.size * (pane.page?.zoom ?? 100) / 100)
                Accessible.name: qsTr("Rendered Markdown")
                onLinkActivated: link => {
                    if (/^https?:\/\//i.test(link)) {
                        confirmLink.destination = link;
                        confirmLink.open();
                    }
                }
            }
            Label {
                visible: !!pane.error || !output.text
                x: 4
                y: 4
                width: Math.max(1, view.width - 18)
                objectName: "markdownHint"
                color: pane.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
                textFormat: Text.PlainText
                text: pane.error || qsTr("Type Markdown in the editor to see it here.")
                wrapMode: Text.Wrap
            }
            WheelHandler {
                acceptedModifiers: Qt.ControlModifier
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: event => {
                    pane.zoomRequested(event.angleDelta.y > 0 ? 1 : -1);
                    event.accepted = true;
                }
            }
        }
    }

    ShellAppDialog {
        id: confirmLink
        property string destination: ""
        title: qsTr("Open link in browser?")
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(460, parent.width - 32)
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        onClosed: {
            destination = "";
            pane.restoreFocus();
        }
        contentItem: ColumnLayout {
            spacing: 12
            ShellScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(120, address.implicitHeight)
                clip: true
                contentWidth: availableWidth
                Label {
                    id: address
                    objectName: "markdownAddress"
                    width: parent.width - 12
                    textFormat: Text.PlainText
                    text: confirmLink.destination
                    color: ShellTheme.onSurface
                    wrapMode: Text.WrapAnywhere
                }
            }
            RowLayout {
                Item { Layout.fillWidth: true }
                ShellButton {
                    objectName: "cancelMarkdownLink"
                    text: qsTr("Cancel")
                    onClicked: confirmLink.reject()
                }
                ShellButton {
                    objectName: "openMarkdownLink"
                    text: qsTr("Open link")
                    onClicked: {
                        const link = confirmLink.destination;
                        confirmLink.close();
                        if (!Qt.openUrlExternally(link))
                            pane.error = qsTr("Could not open that address in the browser.");
                    }
                }
            }
        }
    }
}
