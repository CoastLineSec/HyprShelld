pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "MapLand.js" as Land

FocusScope {
    id: root
    objectName: "weatherMap"
    required property var engine
    required property var snapshot
    property double selectedTime: 0
    signal closed()

    readonly property var place: snapshot.place ?? ({})
    readonly property string placeId: place.id ?? ""
    readonly property var layers: [
        {key: "temperature", label: qsTr("Temperature · °C")},
        {key: "wind", label: qsTr("Wind speed · km/h")},
        {key: "precipitation", label: qsTr("1 h precipitation · mm")},
        {key: "radar", label: qsTr("Radar history · dBZ")},
        {key: "particles", label: qsTr("Surface PM₂.₅ · µg/m³")}
    ]
    readonly property string layerKey: layers[chooser.currentIndex]?.key ?? "temperature"
    readonly property bool radar: layerKey === "radar"
    readonly property string source: radar ? "NOAA" : "ECCC"
    readonly property bool active: visible && enabled && !!engine && snapshot.configured === true
        && !snapshot.paused && !!Window.window?.visible && Window.window.visibility !== Window.Minimized
    readonly property var result: engine?.state ?? ({})
    readonly property bool busy: !!result.busy
    readonly property var times: result.times ?? []
    readonly property int index: times.indexOf(result.frame)
    readonly property var point: (snapshot.hourly ?? []).find(hour => hour.time === result.frame)
    readonly property bool loaded: allowed === source && active
    property string allowed: ""
    property bool playing: false
    property real latitude: 0
    property real longitude: 0
    property int zoom: 2
    property double target: 0
    property var displayedArea: null
    readonly property real latSpan: 32 / Math.pow(2, zoom)
    readonly property real lonSpan: Math.max(1, Math.min(300, latSpan * map.width / Math.max(1, map.height)
        / Math.max(0.35, Math.cos(latitude * Math.PI / 180))))
    readonly property var area: {
        const south = Math.max(-90, Math.min(90 - latSpan, latitude - latSpan / 2));
        const west = Math.max(-180, Math.min(180 - lonSpan, longitude - lonSpan / 2));
        return {south, north: south + latSpan, west, east: west + lonSpan};
    }
    readonly property bool imageCurrent: loaded && displayedArea === area && !!result.image
    property double now: Math.floor(Date.now() / 1000)
    readonly property var stormFeed: snapshot.explore?.storms
    // A current NHC advisory is not a predicted position at another map time.
    readonly property var stormCenters: {
        if (!imageCurrent || !stormFeed || stormFeed.stale || stormFeed.error
            || !Number.isFinite(result.frame) || Math.abs(result.frame - now) > 3600)
            return [];
        return (stormFeed.items ?? []).filter(storm => Number.isFinite(storm.latitude)
            && Number.isFinite(storm.longitude) && Number.isFinite(storm.time)
            && !!storm.name && storm.time > now - 12 * 3600 && storm.time <= now + 60
            && storm.longitude >= area.west && storm.longitude <= area.east
            && storm.latitude >= area.south && storm.latitude <= area.north);
    }
    readonly property string message: snapshot.paused ? qsTr("Updates paused. Resume updates to load a map.")
        : !loaded ? qsTr("Load this view from %1? The map service receives the visible area and requested time.").arg(source)
        : result.error || (busy || reload.running ? qsTr("Loading map…") : "")

    function xFor(lon) { return (lon - area.west) * map.width / lonSpan; }
    function yFor(lat) { return (area.north - lat) * map.height / latSpan; }

    function reset() {
        playing = false;
        latitude = place.lat ?? 0;
        longitude = place.lon ?? 0;
        zoom = 2;
    }
    function pan(dx, dy) {
        playing = false;
        longitude = Math.max(-180, Math.min(180, (area.east + area.west) / 2 + dx * lonSpan));
        latitude = Math.max(-90, Math.min(90, (area.north + area.south) / 2 + dy * latSpan));
    }
    function scaleBy(step) {
        playing = false;
        zoom = Math.max(0, Math.min(5, zoom + step));
    }
    function selectTime(time) {
        target = time;
        if (loaded) reload.restart();
    }
    function stop() {
        playing = false;
        allowed = "";
        reload.stop();
        displayedArea = null;
        if (engine) engine.clear();
    }
    function selectLayer() {
        stop();
        target = radar ? 0 : selectedTime;
    }
    function timestamp(seconds) {
        return seconds ? ShellTime.formatDateTime(new Date(seconds * 1000), false, true) : "";
    }

    Component.onCompleted: {
        reset();
        target = selectedTime;
    }
    Component.onDestruction: stop()
    onPlaceIdChanged: {
        stop();
        reset();
    }
    onActiveChanged: if (!active) stop()
    onAreaChanged: {
        if (loaded) reload.restart();
    }
    onSelectedTimeChanged: if (!radar) selectTime(selectedTime)
    Keys.onEscapePressed: closed()

    Timer {
        interval: 60000
        running: root.active && !!root.stormFeed?.items?.length
        repeat: true
        onRunningChanged: if (running) root.now = Math.floor(Date.now() / 1000)
        onTriggered: root.now = Math.floor(Date.now() / 1000)
    }
    Timer {
        id: reload
        interval: 260
        onTriggered: {
            if (!root.loaded) return;
            root.engine.request(root.layerKey, root.area, root.target);
            root.displayedArea = root.area;
        }
    }
    Timer {
        interval: 1400
        repeat: true
        running: root.playing && root.loaded && !root.busy && !root.result.error && !reload.running
        onTriggered: {
            if (root.index < 0 || root.index >= root.times.length - 1) {
                root.playing = false;
                return;
            }
            root.selectTime(root.times[root.index + 1]);
        }
    }

    component Geography: Canvas {
        required property bool outlines
        anchors.fill: parent
        property var bounds: root.area
        onBoundsChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        function drawPaths(ctx, paths, polygon) {
            ctx.beginPath();
            for (const p of paths) {
                if (p[0] > bounds.east * 100 || p[1] > bounds.north * 100
                        || p[2] < bounds.west * 100 || p[3] < bounds.south * 100) continue;
                ctx.moveTo(root.xFor(p[4] / 100), root.yFor(p[5] / 100));
                for (let j = 6; j < p.length; j += 2)
                    ctx.lineTo(root.xFor(p[j] / 100), root.yFor(p[j + 1] / 100));
                if (polygon) ctx.closePath();
            }
            if (!outlines) {
                ctx.fillStyle = "#68988d";
                ctx.fill();
                return;
            }
            ctx.lineWidth = polygon ? 2.4 : 1.4;
            ctx.strokeStyle = "rgba(0,12,30,0.65)";
            ctx.stroke();
            ctx.lineWidth = polygon ? 1.2 : 0.7;
            ctx.strokeStyle = polygon ? "rgba(255,255,255,0.9)" : "rgba(255,255,255,0.6)";
            ctx.stroke();
        }
        onPaint: {
            const ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            drawPaths(ctx, Land.countries, true);
            if (outlines) drawPaths(ctx, Land.provinces, false);
        }
    }

    FontMetrics {
        id: cityFont
        font.pixelSize: 12
        font.weight: Font.Medium
    }

    readonly property var cityLabels: {
        const labels = [];
        const px = xFor(place.lon ?? 0);
        const py = yFor(place.lat ?? 0);
        const occupied = [{left: px - 14, right: px + pinText.width + 30, y: py}];
        for (const storm of stormCenters) {
            const x = xFor(storm.longitude);
            occupied.push({left: x - 15, right: x + 15, y: yFor(storm.latitude)});
        }
        // Labels are local and ordered by population. Reserve each box before
        // trying smaller cities so the selected place and alerts stay legible.
        for (const [name, lon, lat] of Land.cities) {
            if (lon < area.west * 100 || lon > area.east * 100 || lat < area.south * 100
                || lat > area.north * 100 || name === place.name) continue;
            const x = xFor(lon / 100);
            const y = yFor(lat / 100);
            const right = x + cityFont.advanceWidth(name) + 10;
            if (x < 7 || right > map.width - 6 || y < 12 || y > map.height - 12) continue;
            if (occupied.some(box => right + 8 > box.left && x - 12 < box.right && Math.abs(y - box.y) < 38)) continue;
            labels.push({name, x, y});
            occupied.push({left: x, right, y});
            if (labels.length === 8) break;
        }
        return labels;
    }

    component Note: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurfaceMuted
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.pixelSize: 13
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.width < 500 ? 10 : 18
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            ShellToolButton {
                objectName: "mapBack"
                text: qsTr("Back")
                onClicked: root.closed()
            }
            Note {
                font.pixelSize: 18
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                text: root.place.label || root.place.name || qsTr("Weather maps")
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            stableGutter: true
            clip: true
            revealFocus: true

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 9
                RowLayout {
                    Layout.fillWidth: true
                    ShellComboBox {
                        id: chooser
                        objectName: "mapLayer"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        model: root.layers.map(row => row.label)
                        Accessible.name: qsTr("Weather layer")
                        onActivated: root.selectLayer()
                    }
                    ShellToolButton {
                        objectName: "mapRecentre"
                        text: qsTr("Center")
                        onClicked: root.reset()
                    }
                }
                Note {
                    text: root.radar ? qsTr("NOAA MRMS · Observed radar reflectivity in supported US regions. Gaps can indicate missing coverage.")
                        : root.layerKey === "particles" ? qsTr("ECCC RAQDPS · North America · Modeled fine particles, not an air quality index.")
                        : qsTr("ECCC GDPS · Global forecast · About 15 km resolution. Zooming in does not increase model detail.")
                }
                Note {
                    objectName: "mapNotice"
                    visible: !!text
                    text: root.message
                    color: root.result.error ? ShellTheme.error : ShellTheme.onSurface
                }
                ShellButton {
                    objectName: "mapConsent"
                    Layout.alignment: Qt.AlignLeft
                    visible: !root.loaded || !!root.result.error
                    enabled: root.active
                    text: root.loaded ? qsTr("Try again") : qsTr("Load from %1").arg(root.source)
                    onClicked: {
                        root.playing = false;
                        root.allowed = root.source;
                        reload.restart();
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(260, Math.min(445, root.height - 390))
                    spacing: 6
                    Rectangle {
                        id: map
                        objectName: "mapSurface"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumWidth: 0
                        clip: true
                        focus: true
                        activeFocusOnTab: true
                        color: "#172d44"
                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("%1 map. Arrow keys move the view, plus and minus zoom. Home centers on %2.")
                            .arg(chooser.currentText).arg(root.place.name || "")
                        Keys.onLeftPressed: root.pan(-0.2, 0)
                        Keys.onRightPressed: root.pan(0.2, 0)
                        Keys.onUpPressed: root.pan(0, 0.2)
                        Keys.onDownPressed: root.pan(0, -0.2)
                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_Plus || event.key === Qt.Key_Equal) root.scaleBy(1);
                            else if (event.key === Qt.Key_Minus) root.scaleBy(-1);
                            else if (event.key === Qt.Key_Home) root.reset();
                            else return;
                            event.accepted = true;
                        }

                        Item {
                            anchors.fill: parent
                            transform: Translate { x: drag.deltaX; y: drag.deltaY }
                            Geography { outlines: false }
                            Image {
                                objectName: "mapWeatherImage"
                                anchors.fill: parent
                                cache: false
                                source: root.imageCurrent ? root.result.image : ""
                                opacity: root.radar ? 1 : 0.82
                            }
                            Geography { outlines: true }
                            Repeater {
                                model: root.cityLabels
                                delegate: Rectangle {
                                    id: city
                                    required property var modelData
                                    required property int index
                                    objectName: "mapCity" + index
                                    x: modelData.x - 3
                                    y: modelData.y - 3
                                    width: 6
                                    height: 6
                                    radius: 3
                                    color: "white"
                                    border.color: "#162839"
                                    Label {
                                        x: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        textFormat: Text.PlainText
                                        text: city.modelData.name
                                        color: "white"
                                        font: cityFont.font
                                        style: Text.Outline
                                        styleColor: "#c4122034"
                                    }
                                }
                            }
                            Repeater {
                                model: root.stormCenters
                                delegate: Rectangle {
                                    id: marker
                                    required property var modelData
                                    required property int index
                                    objectName: "mapStorm" + index
                                    x: root.xFor(modelData.longitude) - width / 2
                                    y: root.yFor(modelData.latitude) - height / 2
                                    width: 23
                                    height: width
                                    radius: width / 2
                                    border.color: "white"
                                    border.width: 2
                                    color: "#731b52"
                                    Accessible.ignored: true
                                    Label {
                                        anchors.centerIn: parent
                                        text: String(marker.index + 1)
                                        color: "white"
                                        font.bold: true
                                        font.pixelSize: 12
                                    }
                                }
                            }
                            Rectangle {
                                objectName: "mapPlacePin"
                                x: root.xFor(root.place.lon ?? 0) - width / 2
                                y: root.yFor(root.place.lat ?? 0) - height / 2
                                width: 15
                                height: width
                                radius: width / 2
                                color: "#143662"
                                border.width: 3
                                border.color: "white"
                                Rectangle {
                                    x: Math.max(0, Math.min(parent.width + 2, map.width - parent.x - width - 3))
                                    y: parent.y < height + 6 ? parent.height + 2 : -height - 1
                                    width: pinText.width + 14
                                    height: pinText.height + 6
                                    color: "#df102033"
                                    radius: 5
                                    Label {
                                        id: pinText
                                        anchors.centerIn: parent
                                        width: Math.min(implicitWidth, map.width * 0.55)
                                        color: "white"
                                        font.pixelSize: 13
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        text: root.place.name ?? ""
                                    }
                                }
                            }
                        }
                        MouseArea {
                            id: drag
                            anchors.fill: parent
                            property real fromX
                            property real fromY
                            property real deltaX: 0
                            property real deltaY: 0
                            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            preventStealing: true
                            onPressed: mouse => {
                                map.forceActiveFocus();
                                root.playing = false;
                                fromX = mouse.x;
                                fromY = mouse.y;
                            }
                            onPositionChanged: mouse => {
                                if (!pressed) return;
                                deltaX = mouse.x - fromX;
                                deltaY = mouse.y - fromY;
                            }
                            onReleased: {
                                if (deltaX || deltaY)
                                    root.pan(-deltaX / width, deltaY / height);
                                deltaX = deltaY = 0;
                            }
                            onCanceled: deltaX = deltaY = 0
                            onWheel: wheel => {
                                if (wheel.angleDelta.y)
                                    root.scaleBy(wheel.angleDelta.y > 0 ? 1 : -1);
                            }
                        }
                        Rectangle {
                            anchors.fill: parent
                            color: "transparent"
                            border.width: map.activeFocus ? 2 : 1
                            border.color: map.activeFocus ? ControlMetrics.focusColor : ShellTheme.outline
                        }
                    }
                    Image {
                        objectName: "mapLegend"
                        Layout.preferredWidth: root.width < 500 ? 73 : 110
                        Layout.fillHeight: true
                        Layout.minimumHeight: 0
                        Layout.maximumHeight: Math.max(260, Math.min(445, root.height - 390))
                        // Reserve the legend column while loading. Its width is part of the requested area.
                        visible: !root.radar && root.loaded
                        source: visible && root.result.legend ? root.result.legend : ""
                        fillMode: Image.PreserveAspectFit
                        cache: false
                        z: 1
                        Accessible.name: chooser.currentText
                        Rectangle { z: -1; anchors.fill: parent; color: "white"; radius: 6; visible: !!root.result.legend }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    ShellToolButton {
                        objectName: "mapZoomOut"
                        font.pixelSize: 20
                        text: "−"
                        enabled: root.zoom > 0
                        Accessible.name: qsTr("Zoom out")
                        onClicked: root.scaleBy(-1)
                    }
                    ShellToolButton {
                        objectName: "mapZoomIn"
                        text: "+"
                        font.pixelSize: 20
                        enabled: root.zoom < 5
                        Accessible.name: qsTr("Zoom in")
                        onClicked: root.scaleBy(1)
                    }
                    Note {
                        horizontalAlignment: Text.AlignRight
                        text: root.radar ? qsTr("Weak to strong · Blue, green, yellow, red, magenta")
                            : qsTr("Center %1°, %2°").arg(((root.area.south + root.area.north) / 2).toFixed(2))
                                .arg(((root.area.west + root.area.east) / 2).toFixed(2))
                    }
                }
                Note {
                    objectName: "mapTimestamp"
                    visible: root.imageCurrent
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    text: (root.radar ? qsTr("Observed %1") : qsTr("Forecast valid %1")).arg(root.timestamp(root.result.frame))
                        + (root.result.issue ? qsTr(" · Issued %1").arg(root.timestamp(root.result.issue)) : "")
                }
                Note {
                    visible: root.imageCurrent && !!root.point && !root.radar
                    text: qsTr("%1 at this hour · %2 · %3").arg(root.place.name ?? "")
                        .arg(WeatherFormat.temperature(root.point?.temp, root.snapshot.units, true))
                        .arg(WeatherFormat.condition(root.point))
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: root.loaded && root.times.length > 1
                    ShellToolButton {
                        objectName: "mapPlay"
                        enabled: root.imageCurrent && !root.result.error
                        text: root.playing ? qsTr("Pause") : qsTr("Play")
                        onClicked: {
                            root.playing = !root.playing;
                            if (root.playing && root.index === root.times.length - 1)
                                root.selectTime(root.times[0]);
                        }
                    }
                    ShellSlider {
                        id: slider
                        objectName: "mapTime"
                        Layout.minimumWidth: 32
                        Layout.fillWidth: true
                        from: 0
                        to: Math.max(1, root.times.length - 1)
                        stepSize: 1
                        snapMode: Slider.SnapAlways
                        value: Math.max(0, root.index)
                        Accessible.name: qsTr("Map time")
                        Accessible.description: root.timestamp(root.result.frame)
                        onMoved: {
                            root.playing = false;
                            root.selectTime(root.times[Math.round(value)]);
                        }
                    }
                    ShellToolButton {
                        objectName: "mapNow"
                        text: root.radar ? qsTr("Latest") : qsTr("Now")
                        onClicked: {
                            root.playing = false;
                            root.selectTime(0);
                        }
                    }
                }
                Note {
                    visible: root.stormCenters.length > 0
                    text: qsTr("Latest NOAA National Hurricane Center positions. Each marker shows a storm center at its advisory time. Winds and other hazards can extend far beyond it.")
                }
                Repeater {
                    model: root.stormCenters
                    delegate: Note {
                        required property var modelData
                        required property int index
                        objectName: "mapStormReport" + index
                        color: ShellTheme.onSurface
                        text: qsTr("%1. %2 · %3").arg(index + 1).arg(modelData.name).arg(root.timestamp(modelData.time))
                            + (Number.isFinite(modelData.wind) ? qsTr(" · Wind %1")
                                .arg(WeatherFormat.wind(modelData.wind, root.snapshot.units)) : "")
                    }
                }
                Note {
                    visible: root.loaded
                    text: root.radar ? qsTr("Radar data from NOAA National Weather Service · Map outlines by Natural Earth.")
                        : qsTr("Contains information licenced under the Data Server End-use Licence of Environment and Climate Change Canada. Map outlines by Natural Earth.")
                }
                ShellToolButton {
                    visible: root.loaded
                    text: root.radar ? qsTr("NOAA radar information") : qsTr("ECCC data licence")
                    onClicked: Qt.openUrlExternally(root.radar ? "https://radar.weather.gov/" : "https://eccc-msc.github.io/open-data/en/licence/")
                }
            }
        }
    }
}
