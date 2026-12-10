pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import "TimeZoneLand.js" as Land

Item {
    id: root

    property real zoneLatitude: NaN
    property real zoneLongitude: NaN
    property real detectedLatitude: NaN
    property real detectedLongitude: NaN
    property string zoneName: ""
    property bool interactive: true
    signal picked(real latitude, real longitude)

    objectName: "timeZoneMap"
    implicitWidth: 520
    implicitHeight: Math.max(180, Math.min(360, width / 2.15))
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true
    Accessible.role: Accessible.Graphic
    Accessible.name: zoneName ? qsTr("Time zone map, %1").arg(zoneName) : qsTr("Time zone map")
    Accessible.description: hasFix ? qsTr("A pin marks your approximate location.") : ""

    readonly property bool hasZone: validPosition(zoneLatitude, zoneLongitude)
    readonly property bool hasFix: validPosition(detectedLatitude, detectedLongitude)
    readonly property point zonePoint: hasZone ? pointFor(zoneLatitude, zoneLongitude) : Qt.point(0, 0)
    readonly property point fixPoint: hasFix ? pointFor(detectedLatitude, detectedLongitude) : Qt.point(0, 0)
    readonly property rect plotRect: {
        const w = Math.max(0, Math.min(width - 28, (height - 20) * 2.42));
        const h = Math.max(0, Math.min(height - 20, w / 1.9));
        return Qt.rect((width - w) / 2, (height - h) / 2, w, h);
    }

    function validPosition(latitude, longitude) {
        return Number.isFinite(latitude) && Math.abs(latitude) <= 90
            && Number.isFinite(longitude) && Math.abs(longitude) <= 180;
    }
    function pointFor(latitude, longitude) {
        return Qt.point(plotRect.x + (longitude + 180) / 360 * plotRect.width,
                        plotRect.y + (90 - latitude) / 180 * plotRect.height);
    }

    Rectangle {
        anchors.fill: parent
        radius: 12
        gradient: Gradient {
            GradientStop { position: 0; color: ShellTheme.overlay(ShellTheme.info, 0.14, ShellTheme.isLight ? ShellTheme.floating : ShellTheme.well) }
            GradientStop { position: 1; color: ShellTheme.overlay(ShellTheme.primary, 0.08, ShellTheme.isLight ? ShellTheme.floating : ShellTheme.well) }
        }
    }

    Canvas {
        id: atlas
        anchors.fill: parent
        antialiasing: true
        readonly property color north: ShellTheme.overlay(ShellTheme.info, 0.55, ShellTheme.floating)
        readonly property color south: ShellTheme.overlay(ShellTheme.primary, 0.48, ShellTheme.floating)
        readonly property color ink: ShellTheme.onSurface
        onNorthChanged: requestPaint()
        onSouthChanged: requestPaint()
        onInkChanged: requestPaint()
        onCanvasSizeChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            const plot = root.plotRect;
            if (plot.width <= 0 || plot.height <= 0) return;
            ctx.clearRect(0, 0, width, height);
            ctx.beginPath();
            ctx.roundedRect(0, 0, width, height, 12, 12);
            ctx.clip();

            // The coastline, markers and pointer use the same equirectangular grid.
            const sx = plot.width / 3600;
            const sy = plot.height / 1800;
            ctx.translate(width / 2, height / 2);
            ctx.beginPath();
            for (const ring of Land.rings) {
                ctx.moveTo(ring[0] * sx, -ring[1] * sy);
                for (let i = 2; i < ring.length; i += 2)
                    ctx.lineTo(ring[i] * sx, -ring[i + 1] * sy);
                ctx.closePath();
            }
            const land = ctx.createLinearGradient(0, -plot.height / 2, 0, plot.height / 2);
            land.addColorStop(0, north);
            land.addColorStop(0.82, south);
            land.addColorStop(1, Qt.alpha(south, 0));
            ctx.fillStyle = land;
            ctx.fill();
            ctx.lineWidth = 0.8;
            const coast = ctx.createLinearGradient(0, -plot.height / 2, 0, plot.height / 2);
            coast.addColorStop(0.82, Qt.alpha(ink, 0.26));
            coast.addColorStop(1, Qt.alpha(ink, 0));
            ctx.strokeStyle = coast;
            ctx.stroke();

            ctx.beginPath();
            for (let x = -1800; x <= 1800; x += 300) {
                ctx.moveTo(x * sx, -height / 2);
                ctx.lineTo(x * sx, height / 2);
            }
            for (let y = -600; y <= 600; y += 300) {
                ctx.moveTo(-width / 2, y * sy);
                ctx.lineTo(width / 2, y * sy);
            }
            ctx.strokeStyle = Qt.alpha(ink, 0.09);
            ctx.stroke();
        }
    }

    Item {
        id: plotArea
        x: root.plotRect.x
        y: root.plotRect.y
        width: root.plotRect.width
        height: root.plotRect.height
        enabled: root.interactive && width > 0 && height > 0
        HoverHandler { cursorShape: Qt.CrossCursor }
        TapHandler {
            onTapped: event => root.picked(90 - 180 * event.position.y / plotArea.height,
                                           360 * event.position.x / plotArea.width - 180)
        }
    }

    Rectangle {
        id: marker
        objectName: "timeZoneMarker"
        visible: root.hasZone && (!root.hasFix || Math.abs(root.fixPoint.x - root.zonePoint.x) > 15
                                  || Math.abs(root.fixPoint.y - root.zonePoint.y) > 15)
        x: root.zonePoint.x - width / 2
        y: root.zonePoint.y - height / 2
        width: 12
        height: width
        radius: width / 2
        color: ShellTheme.primary
        border.color: ShellTheme.primaryForeground
        border.width: 2

        Rectangle {
            anchors.centerIn: parent
            width: 24
            height: width
            radius: width / 2
            color: Qt.alpha(ShellTheme.primary, 0.26)
            border.color: Qt.alpha(ShellTheme.primary, 0.65)
        }
    }

    Label {
        id: zoneLabel
        objectName: "timeZoneMarkerLabel"
        visible: root.hasZone && text.length > 0 && width > 44
        text: root.zoneName.split("/").pop().replace(/_/g, " ")
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.family: ShellTheme.fontFamily
        font.weight: Font.DemiBold
        font.pixelSize: 12
        color: ShellTheme.onSurface
        leftPadding: 9
        rightPadding: 9
        topPadding: 4
        bottomPadding: 4
        width: Math.min(implicitWidth, Math.max(0, root.width / 2 - 24))
        readonly property bool fitsRight: root.zonePoint.x + 16 + width <= root.width - 6
        readonly property bool pinToRight: root.hasFix && root.fixPoint.x > root.zonePoint.x
            && root.fixPoint.x <= root.zonePoint.x + width + 28
            && Math.abs(root.fixPoint.y - root.zonePoint.y) < 40
        x: fitsRight && !(pinToRight && root.zonePoint.x > width + 22)
            ? root.zonePoint.x + 16 : root.zonePoint.x - width - 16
        y: {
            let top = root.zonePoint.y - height / 2;
            if (root.hasFix && root.fixPoint.x + 14 > x && root.fixPoint.x - 14 < x + width
                    && Math.abs(root.zonePoint.y - root.fixPoint.y) < 46)
                top = root.fixPoint.y < pin.height || root.fixPoint.y + height + 8 > root.height
                    ? root.fixPoint.y - height - (root.fixPoint.y < pin.height ? 6 : 40) : root.fixPoint.y + 8;
            return Math.max(4, Math.min(root.height - height - 4, top));
        }
        background: Rectangle {
            radius: 8
            color: Qt.alpha(ShellTheme.isLight ? ShellTheme.floating : ShellTheme.well, 0.96)
            border.color: Qt.alpha(ShellTheme.primary, 0.65)
        }
        Accessible.ignored: true
    }

    Rectangle {
        visible: root.hasFix
        x: root.fixPoint.x - width / 2
        y: root.fixPoint.y - height / 2
        width: 24
        height: 14
        radius: height / 2
        color: Qt.alpha(ShellTheme.primary, 0.32)
        border.color: Qt.alpha(ShellTheme.primary, 0.6)
    }

    Canvas {
        id: pin
        objectName: "timeZonePin"
        visible: root.hasFix
        width: 28
        height: 34
        x: root.fixPoint.x - width / 2
        y: root.fixPoint.y - height
        transformOrigin: Item.Bottom
        rotation: root.fixPoint.y < height ? 180 : 0
        antialiasing: true
        readonly property color fillColor: ShellTheme.primary
        readonly property color rim: ShellTheme.primaryForeground
        onFillColorChanged: requestPaint()
        onRimChanged: requestPaint()
        onVisibleChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            ctx.clearRect(0, 0, width, height);
            ctx.beginPath();
            ctx.moveTo(14, 32.5);
            ctx.bezierCurveTo(11, 28, 2, 21, 2, 14);
            ctx.arc(14, 14, 12, Math.PI, 2 * Math.PI);
            ctx.bezierCurveTo(26, 21, 17, 28, 14, 32.5);
            ctx.closePath();
            ctx.fillStyle = fillColor;
            ctx.fill();
            ctx.lineWidth = 2;
            ctx.strokeStyle = rim;
            ctx.stroke();
            ctx.beginPath();
            ctx.arc(14, 14, 5, 0, 2 * Math.PI);
            ctx.fillStyle = rim;
            ctx.fill();
        }
    }
}
