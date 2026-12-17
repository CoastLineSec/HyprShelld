pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root
    required property string fragment
    required property bool rendererAvailable
    required property Flickable viewport
    property string messageKey: ""
    property bool plain: false
    readonly property var document: panel.item
    readonly property bool failed: !rendererAvailable || panel.status === Loader.Error || !!document?.failed
    readonly property bool showing: !plain && !failed && !!document?.ready
    readonly property string stylesheet: {
        const compact = ControlMetrics.precise;
        const gap = 6 + ControlMetrics.panelGap;
        const primary = rgb(ShellTheme.accentText);
        const line = rgb(ShellTheme.outline);
        const well = rgb(ShellTheme.well);
        const radius = ControlMetrics.menuRadius + "px";
        const family = ShellTheme.fontFamily.replace(/[^\p{L}\p{N} ._-]/gu, "");
        return "body{margin:0;font:" + (compact ? "14px/1.45" : "15px/1.55")
            + " '" + family + "',sans-serif;color:" + rgb(ShellTheme.onSurface)
            + ";overflow-wrap:anywhere}body>:first-child{margin-top:0}"
            + "p,ul,ol,blockquote,pre,table{margin:0 0 " + gap + "px}li{margin-block:3px}"
            + "h1,h2,h3,h4,h5,h6{line-height:1.2;margin:1em 0 .5em;font-weight:"
            + (ControlMetrics.structured ? 600 : 650) + "}h1{font-size:1.48em}h2{font-size:1.26em}h3{font-size:1.1em}"
            + "blockquote,pre{padding:" + gap + "px;background:" + well + ";border-radius:" + radius + "}"
            + "blockquote{border-inline-start:3px solid " + primary + "}blockquote>:last-child{margin-bottom:0}"
            + "pre,code{white-space:pre-wrap}table{border-spacing:0;width:100%;table-layout:fixed;"
            + "border:1px solid " + line + ";border-radius:" + radius + ";overflow:hidden}"
            + "th,td{padding:" + (compact ? 5 : 8) + "px;text-align:start;vertical-align:top}"
            + "th{background:" + well + ";color:" + primary + "}"
            + "tr+tr td,tbody+tbody td,thead+tbody td{border-top:1px solid " + line + "}"
            + "hr{border:none;border-top:1px solid " + line + "}"
            + "::selection{background:" + rgb(ShellTheme.primary) + ";color:" + rgb(ShellTheme.primaryForeground) + "}";
    }

    visible: !!fragment
    spacing: ControlMetrics.panelGap + 6

    function rgb(value: color): string {
        return "rgb(" + Math.round(value.r * 255) + "," + Math.round(value.g * 255) + "," + Math.round(value.b * 255) + ")";
    }

    function load() {
        if (fragment && rendererAvailable && !plain && visible)
            panel.setSource("qrc:/mail/MailDocument.qml", {fragment, stylesheet});
    }
    function reload() {
        // Destroy the old profile before the new message becomes visible.
        panel.source = "";
        Qt.callLater(load);
    }

    onMessageKeyChanged: {
        plain = false;
        reload();
    }
    onFragmentChanged: {
        plain = false;
        reload();
    }
    onVisibleChanged: reload()
    onRendererAvailableChanged: reload()
    onStylesheetChanged: reload()
    onPlainChanged: reload()

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Label {
            objectName: "emailFormatStatus"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            wrapMode: Text.Wrap
            text: root.failed ? qsTr("Formatting unavailable. Showing plain text.")
                : root.plain ? qsTr("Plain text") : qsTr("Remote content blocked")
        }
        EmailButton {
            objectName: "emailFormatSwitch"
            visible: !root.failed
            text: root.plain ? qsTr("Show formatting") : qsTr("Plain text")
            Accessible.name: root.plain ? text : qsTr("Show plain text")
            implicitHeight: ControlMetrics.precise ? 30 : 34
            implicitWidth: contentItem.implicitWidth + horizontalPadding * 2 + 2
            onClicked: root.plain = !root.plain
        }
    }

    Loader {
        id: panel
        objectName: "emailFormattedPanel"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: root.showing ? Math.min(8192, Math.max(32, Math.ceil(root.document.contentsSize.height))) : 1
        opacity: root.showing ? 1 : 0
        enabled: root.showing
        clip: true

        // WebEngine consumes wheel input even when the page fits. Give the
        // surrounding reader the scroll until a very long document needs it.
        Item {
            anchors.fill: parent
            z: 1
            WheelHandler {
                target: null
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: event => {
                    const view = root.viewport;
                    const delta = event.pixelDelta.y || event.angleDelta.y / 120 * 60;
                    if (!view || !root.showing || !delta || (delta > 0 && root.document.scrollPosition.y > 0)
                            || (delta < 0 && view.atYEnd)) {
                        event.accepted = false;
                        return;
                    }
                    const end = view.originY + Math.max(0, view.contentHeight - view.height);
                    view.contentY = Math.max(view.originY, Math.min(end, view.contentY - delta));
                    event.accepted = true;
                }
            }
        }
    }
}
