pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: panel
    required property var files
    required property int row
    required property var entry
    required property bool showContent
    property int limitMiB: 0
    property bool compact: false
    property int offset: 0
    readonly property string path: entry ? (files.path === "/" ? "/" : files.path + "/") + entry.fileName : ""
    readonly property bool previewable: visible && showContent && !!entry && !entry.isLink && !entry.isFolder && !path.includes("/.")
    readonly property string textPreview: previewable && entry.kind === "text" && row >= 0 ? files.previewText(row) : ""
    readonly property bool video: entry?.kind === "video"
    readonly property bool paged: video || entry?.kind === "pdf"
    onPathChanged: offset = 0
    spacing: compact ? 5 : 9

    Label {
        visible: !panel.entry
        Layout.fillWidth: true
        Layout.fillHeight: true
        text: qsTr("Select an item")
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: ShellTheme.onSurfaceMuted
    }

    Rectangle {
        visible: !!panel.entry
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 0
        radius: ControlMetrics.menuRadius
        color: ShellTheme.canvas
        clip: true

        MediaImage {
            id: image
            objectName: "mediaImage"
            anchors.fill: parent
            anchors.margins: 6
            path: panel.previewable ? panel.path : ""
            kind: panel.entry?.kind ?? ""
            revision: panel.entry?.modified?.getTime() ?? 0
            offset: panel.offset
            limitMiB: panel.limitMiB
        }
        ShellScrollView {
            id: textScroll
            anchors.fill: parent
            anchors.margins: 10
            visible: !!panel.textPreview
            contentWidth: availableWidth
            clip: true
            TextEdit {
                objectName: "mediaText"
                width: textScroll.availableWidth
                text: panel.textPreview
                textFormat: TextEdit.PlainText
                color: ShellTheme.onSurface
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                onTextChanged: if (textScroll.contentItem instanceof Flickable) (textScroll.contentItem as Flickable).contentY = 0
            }
        }
        ColumnLayout {
            visible: !image.ready && !panel.textPreview
            anchors.centerIn: parent
            width: parent.width - 16
            FileIcon {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredHeight: Math.max(0, Math.min(78, parent.parent.height - 38))
                Layout.preferredWidth: Layout.preferredHeight
                name: panel.entry?.kind || "file"
                link: !!panel.entry?.isLink
            }
            Label {
                visible: parent.parent.height > 45 && panel.showContent && !panel.entry?.isFolder
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                color: ShellTheme.onSurfaceMuted
                elide: Text.ElideRight
                text: image.loading ? qsTr("Loading…") : qsTr("Preview unavailable")
            }
        }
    }

    RowLayout {
        visible: panel.previewable && panel.paged && !panel.compact
        Layout.alignment: Qt.AlignHCenter
        ShellToolButton {
            objectName: "mediaEarlier"
            text: panel.video ? qsTr("−5 s") : qsTr("Back")
            Accessible.name: panel.video ? qsTr("Earlier frame") : qsTr("Previous page")
            enabled: panel.offset > 0 && !image.loading
            onClicked: panel.offset = Math.max(0, panel.offset - (panel.video ? 5 : 1))
        }
        Label {
            text: panel.video ? qsTr("Frame at %1 s").arg(panel.offset) : qsTr("Page %1").arg(panel.offset + 1)
            color: ShellTheme.onSurface
        }
        ShellToolButton {
            objectName: "mediaLater"
            text: panel.video ? qsTr("+5 s") : qsTr("Next")
            Accessible.name: panel.video ? qsTr("Later frame") : qsTr("Next page")
            enabled: image.ready && panel.offset < 86400
            onClicked: panel.offset += panel.video ? 5 : 1
        }
    }
    Label {
        visible: !!panel.entry
        objectName: "mediaName"
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        textFormat: Text.PlainText
        text: panel.entry?.fileName ?? ""
        color: ShellTheme.onSurface
        font.weight: Font.DemiBold
        elide: Text.ElideMiddle
    }
    Label {
        visible: !!panel.entry && (!panel.compact || panel.height > 150)
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        textFormat: Text.PlainText
        text: {
            const entry = panel.entry;
            if (!entry)
                return "";
            const size = entry.isLink ? qsTr("Symbolic link") : entry.isFolder ? qsTr("Folder") : entry.sizeText;
            return isNaN(entry.modified.getTime()) ? size : size + "  ·  " + ShellTime.formatDateTime(entry.modified);
        }
        elide: Text.ElideRight
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 12
    }
    Label {
        visible: panel.compact && !!panel.entry && panel.height > 230
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        textFormat: Text.PlainText
        text: panel.path
        wrapMode: Text.WrapAnywhere
        maximumLineCount: 2
        elide: Text.ElideMiddle
        color: ShellTheme.onSurfaceMuted
        font.pixelSize: 12
    }
}
