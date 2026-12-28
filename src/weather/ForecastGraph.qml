pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellSectionBackground {
    id: graph
    objectName: "weatherGraph"
    required property var rows
    required property int current
    required property string units
    signal picked(double time)

    readonly property var options: [
        {key: "temp", label: qsTr("Temperature")},
        {key: "feels", label: qsTr("Feels like")},
        {key: "precip", label: qsTr("Precipitation")},
        {key: "probability", label: qsTr("Precipitation chance")},
        {key: "snow", label: qsTr("Snowfall")},
        {key: "wind", label: qsTr("Wind")},
        {key: "gust", label: qsTr("Wind gusts")},
        {key: "pressure", label: qsTr("Air pressure")},
        {key: "humidity", label: qsTr("Humidity")},
        {key: "dew", label: qsTr("Dew point")},
        {key: "clouds", label: qsTr("Cloud cover")},
        {key: "visibility", label: qsTr("Visibility")},
        {key: "uv", label: qsTr("UV index")},
        {key: "uvClearSky", label: qsTr("Clear-sky UV index")}
    ]
    readonly property var choices: options.filter(option => rows.some(row => Number.isFinite(row[option.key])))
    property string preference: "temp"
    readonly property int index: Math.max(0, choices.findIndex(item => item.key === preference))
    readonly property string key: choices[index]?.key || "temp"
    readonly property var sample: rows[current] ?? ({})
    readonly property bool bars: ["precip", "probability", "snow"].includes(key)
    readonly property var values: rows.map(row => row[key]).filter(Number.isFinite)
    readonly property real low: bars || !values.length ? 0 : Math.min(...values)
    readonly property real high: values.length ? Math.max(...values) : 0
    readonly property bool rtl: LayoutMirroring.enabled
    readonly property color ink: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.appAccent("Weather")
    readonly property string interval: sample.interval === 1 ? qsTr("1 hour")
        : sample.interval > 1 ? qsTr("%1 hours").arg(sample.interval) : ""
    readonly property string caption: {
        const time = [WeatherFormat.hour(sample), sample.abbreviation].filter(Boolean).join(" ");
        const parts = [WeatherFormat.date(sample), time, WeatherFormat.condition(sample)];
        if ((bars || key === "gust") && interval)
            parts.push(qsTr("Next %1").arg(interval));
        else if (key === "wind" && Number.isFinite(sample.direction))
            parts.push(qsTr("From %1").arg(WeatherFormat.direction(sample.direction)));
        return parts.join("  ·  ");
    }

    implicitHeight: body.implicitHeight + 28

    function format(value): string {
        if (!Number.isFinite(value))
            return WeatherFormat.unknown;
        switch (key) {
        case "temp": case "feels": case "dew": return WeatherFormat.temperature(value, units, true);
        case "wind": case "gust": return WeatherFormat.wind(value, units);
        case "humidity": case "clouds": case "probability": return WeatherFormat.percent(value);
        case "precip": return WeatherFormat.precipitation(value, units);
        case "visibility": return WeatherFormat.distance(value, units);
        case "pressure": return WeatherFormat.pressure(value, units);
        case "snow":
            return units === "imperial" ? qsTr("%1 in").arg((value / 2.54).toLocaleString(Qt.locale(), "f", 2))
                : qsTr("%1 cm").arg(value.toLocaleString(Qt.locale(), "f", 1));
        default: return value.toLocaleString(Qt.locale(), "f", 1);
        }
    }

    // Space samples by elapsed time, including clock changes and gaps.
    function at(index: int): real {
        if (rows.length < 2)
            return plot.width / 2;
        const elapsed = rows[index].time - rows[0].time;
        const duration = rows[rows.length - 1].time - rows[0].time;
        const ratio = elapsed / duration;
        return 6 + (rtl ? 1 - ratio : ratio) * Math.max(0, plot.width - 12);
    }

    function ordinate(value): real {
        const scale = high === low ? (bars ? 0 : 0.5) : (value - low) / (high - low);
        return plot.height - 6 - scale * (plot.height - 12);
    }

    function select(index: int) {
        if (index >= 0 && index < rows.length && index !== current)
            picked(rows[index].time);
    }

    function scrub(x: real) {
        let nearest = 0;
        for (let i = 1; i < rows.length; ++i) {
            if (Math.abs(x - at(i)) < Math.abs(x - at(nearest)))
                nearest = i;
        }
        select(nearest);
    }

    component TextLine: Label {
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        font.pixelSize: 13
    }

    ColumnLayout {
        id: body
        anchors.fill: parent
        anchors.margins: 14
        spacing: 8
        GridLayout {
            Layout.fillWidth: true
            columns: width < 430 ? 1 : 2
            ShellComboBox {
                id: metric
                objectName: "weatherMetric"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: qsTr("Graph measurement")
                model: graph.choices
                textRole: "label"
                currentIndex: graph.index
                onActivated: index => {
                    graph.preference = graph.choices[index].key;
                    currentIndex = Qt.binding(() => graph.index);
                }
            }
            TextLine {
                objectName: "weatherGraphValue"
                text: graph.format(graph.sample[graph.key])
                color: graph.ink
                font.pixelSize: 24
                font.weight: Font.DemiBold
            }
        }
        TextLine {
            objectName: "weatherGraphCaption"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: graph.caption
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            ColumnLayout {
                Layout.preferredHeight: plot.height
                TextLine { text: graph.high > graph.low ? graph.format(graph.high) : "" }
                Item { Layout.fillHeight: true }
                TextLine { text: graph.high > graph.low || graph.bars ? graph.format(graph.low) : "" }
            }
            Item {
                id: plot
                objectName: "weatherPlot"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: 128
                activeFocusOnTab: true
                Accessible.role: Accessible.Slider
                Accessible.name: graph.choices[graph.index]?.label ?? ""
                Accessible.description: graph.caption + ", " + graph.format(graph.sample[graph.key])
                Accessible.onIncreaseAction: graph.select(graph.current + 1)
                Accessible.onDecreaseAction: graph.select(graph.current - 1)
                Keys.onRightPressed: graph.select(graph.current + (graph.rtl ? -1 : 1))
                Keys.onLeftPressed: graph.select(graph.current + (graph.rtl ? 1 : -1))
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                        graph.select(event.key === Qt.Key_Home ? 0 : graph.rows.length - 1);
                        event.accepted = true;
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: -2
                    color: "transparent"
                    radius: 5
                    border.color: ControlMetrics.focusColor
                    border.width: plot.activeFocus ? ControlMetrics.focusWidth : 0
                }
                Repeater {
                    model: 3
                    Rectangle {
                        required property int index
                        width: plot.width
                        y: 6 + index * (plot.height - 12) / 2
                        height: 1
                        color: ShellTheme.outline
                    }
                }
                Repeater {
                    model: graph.rows
                    Item {
                        id: dot
                        required property var modelData
                        required property int index
                        readonly property var next: graph.rows[index + 1]
                        readonly property bool active: graph.current === index
                        readonly property var value: modelData[graph.key]
                        readonly property bool valid: Number.isFinite(value)
                        readonly property real offset: valid ? graph.ordinate(value) : 0
                        x: index < graph.rows.length ? graph.at(index) : 0
                        Rectangle {
                            width: 1
                            height: plot.height
                            color: graph.ink
                            visible: dot.active
                        }
                        Rectangle {
                            // Do not interpolate missing periods or accumulated quantities.
                            visible: !graph.bars && dot.valid && Number.isFinite(dot.next?.[graph.key])
                                && dot.next.time - dot.modelData.time === dot.modelData.interval * 3600
                            readonly property real dx: visible ? graph.at(dot.index + 1) - dot.x : 0
                            readonly property real dy: visible ? graph.ordinate(dot.next[graph.key]) - dot.offset : 0
                            y: dot.offset - 1
                            transformOrigin: Item.Left
                            width: Math.sqrt(dx * dx + dy * dy)
                            height: 2
                            rotation: Math.atan2(dy, dx) * 180 / Math.PI
                            color: graph.ink
                            antialiasing: true
                        }
                        Rectangle {
                            visible: dot.valid && graph.bars
                            width: Math.max(2, Math.min(12, plot.width / Math.max(1, graph.rows.length) * 0.54))
                            x: -width / 2
                            y: dot.offset
                            height: Math.max(2, plot.height - 6 - y)
                            color: graph.ink
                            radius: 2
                            opacity: dot.active ? 1 : 0.65
                        }
                        Rectangle {
                            visible: dot.valid && (!graph.bars || dot.active)
                            width: dot.active ? 11 : 5
                            height: width
                            radius: width / 2
                            x: -radius
                            y: dot.offset - radius
                            border.width: dot.active ? 3 : 0
                            border.color: graph.ink
                            color: dot.active ? ShellTheme.card : graph.ink
                        }
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.CrossCursor
                    onPressed: mouse => {
                        plot.forceActiveFocus(Qt.MouseFocusReason);
                        graph.scrub(mouse.x);
                    }
                    onPositionChanged: mouse => { if (pressed) graph.scrub(mouse.x); }
                }
                RowLayout {
                    anchors.top: parent.bottom
                    anchors.topMargin: 3
                    width: parent.width
                    TextLine { text: WeatherFormat.hour(graph.rows[0]) }
                    Item { Layout.fillWidth: true }
                    TextLine {
                        visible: graph.rows.length > 1
                        text: WeatherFormat.hour(graph.rows[graph.rows.length - 1])
                    }
                }
            }
        }
        Item { Layout.preferredHeight: 16 }
    }
}
