pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: dial

    required property real progress
    required property string heading
    required property string value
    required property string caption
    property color accent: ShellTheme.appAccent("Clock")

    implicitHeight: 260
    implicitWidth: implicitHeight

    Canvas {
        id: ring
        anchors.fill: parent
        readonly property color ink: dial.accent
        readonly property color track: ShellTheme.track
        readonly property color marks: ShellTheme.onSurfaceMuted
        readonly property real fraction: Math.min(1, Math.max(0, dial.progress))
        readonly property bool squared: ControlMetrics.precise || ControlMetrics.structured
        onInkChanged: requestPaint()
        onTrackChanged: requestPaint()
        onMarksChanged: requestPaint()
        onFractionChanged: requestPaint()
        onSquaredChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            ctx.clearRect(0, 0, width, height);
            const size = Math.min(width, height);
            if (size < 10)
                return;
            ctx.translate(width / 2, height / 2);
            const r = size * 0.47;
            const start = -Math.PI / 2;
            ctx.lineWidth = size * (squared ? 0.024 : 0.035);
            ctx.lineCap = squared ? "butt" : "round";
            ctx.strokeStyle = track;
            ctx.beginPath();
            ctx.arc(0, 0, r, 0, Math.PI * 2);
            ctx.stroke();
            if (fraction > 0) {
                ctx.strokeStyle = ink;
                ctx.beginPath();
                ctx.arc(0, 0, r, start, start + 2 * Math.PI * fraction);
                ctx.stroke();
            }
            ctx.strokeStyle = marks;
            for (let i = 0; i < 60; ++i) {
                const major = i % 5 === 0;
                ctx.lineWidth = major ? 2 : 1;
                ctx.globalAlpha = major ? 0.95 : 0.48;
                ctx.beginPath();
                ctx.moveTo(0, -size * 0.423);
                ctx.lineTo(0, -size * (major ? 0.389 : 0.408));
                ctx.stroke();
                ctx.rotate(Math.PI / 30);
            }
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(dial.width, dial.height) * 0.74
        spacing: dial.height < 230 ? 1 : 5
        Label {
            objectName: "clockDialHeading"
            Layout.fillWidth: true
            Layout.maximumWidth: Math.min(dial.width, dial.height) * 0.56
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignHCenter
            horizontalAlignment: Text.AlignHCenter
            text: dial.heading
            textFormat: Text.PlainText
            color: ShellTheme.onSurfaceMuted
            font.weight: Font.Medium
            elide: Text.ElideRight
        }
        Label {
            objectName: "clockDialValue"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            horizontalAlignment: Text.AlignHCenter
            text: dial.value
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            font.pixelSize: Math.round(dial.height * 0.20)
            font.weight: Font.Medium
            font.features: ({tnum: 1})
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 16
        }
        Label {
            objectName: "clockDialCaption"
            Layout.alignment: Qt.AlignHCenter
            fontSizeMode: Text.HorizontalFit
            font.pixelSize: dial.height < 230 ? 12 : 14
            minimumPixelSize: 11
            Layout.fillWidth: true
            Layout.maximumWidth: Math.min(dial.width, dial.height) * 0.59
            Layout.minimumWidth: 0
            horizontalAlignment: Text.AlignHCenter
            text: dial.caption
            textFormat: Text.PlainText
            color: ShellTheme.appAccent("Clock")
            font.weight: Font.Medium
        }
    }
}
