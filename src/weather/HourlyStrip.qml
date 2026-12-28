pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: strip
    objectName: daily ? "weatherDaily" : "weatherHourly"
    property bool daily: false
    required property var rows
    required property string units
    required property int selected
    signal picked(int index)

    implicitHeight: content.implicitHeight + (daily ? 20 : 0)
    readonly property color accent: ShellTheme.appAccent("Weather")
    readonly property real minimum: Math.min(...rows.map(row => row.temp).filter(Number.isFinite))
    readonly property real maximum: Math.max(...rows.map(row => row.temp).filter(Number.isFinite))

    function point(index) {
        const temp = rows[index]?.temp;
        return Number.isFinite(temp) && maximum > minimum ? 126 - 28 * (temp - minimum) / (maximum - minimum) : 112;
    }

    ShellSectionBackground { anchors.fill: parent; visible: strip.daily }
    HoverHandler { id: hover }
    readonly property bool rtl: LayoutMirroring.enabled

    function select(index: int) {
        if (index < 0 || index >= rows.length)
            return;
        picked(index);
        list.positionViewAtIndex(index, ListView.Contain);
    }

    function reveal() {
        if (rows.length)
            list.positionViewAtIndex(Math.max(0, selected), ListView.Contain);
    }
    onSelectedChanged: Qt.callLater(reveal)
    onRowsChanged: Qt.callLater(reveal)
    onWidthChanged: Qt.callLater(reveal)

    ColumnLayout {
        id: content
        anchors.fill: parent
        anchors.margins: strip.daily ? 10 : 0
        spacing: 5
        RowLayout {
            Layout.fillWidth: true
            Label {
                text: strip.daily ? qsTr("Daily forecast") : qsTr("Hourly forecast")
                Layout.fillWidth: true
                Layout.leftMargin: strip.daily ? 6 : 0
                Layout.alignment: strip.daily ? Qt.AlignVCenter : Qt.AlignTop
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                font.pixelSize: strip.daily ? 16 : 18
                Accessible.role: Accessible.Heading
            }
            ShellToolButton {
                objectName: strip.daily ? "weatherPreviousDays" : "weatherEarlier"
                text: strip.rtl ? "›" : "‹"
                Layout.preferredHeight: strip.daily ? implicitHeight : 32
                opacity: strip.daily || hover.hovered || visualFocus || ControlMetrics.highContrast ? 1 : 0
                Accessible.name: strip.daily ? qsTr("Earlier days") : qsTr("Earlier hours")
                font.pixelSize: 23
                enabled: !list.atXBeginning
                onClicked: list.positionViewAtIndex(Math.max(0, list.firstVisible - list.slots), ListView.Beginning)
            }
            ShellToolButton {
                objectName: strip.daily ? "weatherNextDays" : "weatherLater"
                text: strip.rtl ? "‹" : "›"
                Layout.preferredHeight: strip.daily ? implicitHeight : 32
                opacity: strip.daily || hover.hovered || visualFocus || ControlMetrics.highContrast ? 1 : 0
                Accessible.name: strip.daily ? qsTr("Later days") : qsTr("Later hours")
                font.pixelSize: 23
                enabled: !list.atXEnd
                onClicked: list.positionViewAtIndex(Math.min(list.count - 1, list.firstVisible + list.slots), ListView.Beginning)
            }
        }

        ListView {
            id: list
            objectName: strip.daily ? "weatherDays" : "weatherHours"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: strip.daily ? 133 : 163
            orientation: ListView.Horizontal
            spacing: strip.daily ? 4 : 0
            model: strip.rows
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            snapMode: ListView.SnapToItem
            activeFocusOnTab: true
            keyNavigationEnabled: false
            currentIndex: strip.selected
            readonly property int slots: strip.daily ? Math.max(1, Math.floor(width / 112))
                : Math.max(1, Math.min(8, Math.floor(width / 52)))
            readonly property real step: (width + spacing) / slots
            readonly property int firstVisible: Math.max(0, Math.round(
                (strip.rtl ? -contentX - width : contentX - originX) / step))
            Keys.onLeftPressed: strip.select(currentIndex + (strip.rtl ? 1 : -1))
            Keys.onRightPressed: strip.select(currentIndex + (strip.rtl ? -1 : 1))
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                    strip.select(event.key === Qt.Key_Home ? 0 : count - 1);
                    event.accepted = true;
                }
            }
            onActiveFocusChanged: if (activeFocus) strip.reveal()
            ScrollBar.horizontal: ShellScrollBar {}
            delegate: AbstractButton {
                id: hour
                required property int index
                required property var modelData
                objectName: (strip.daily ? "weatherDay" : "weatherHour") + index
                readonly property bool selectedHour: strip.selected === index
                readonly property string timeLabel: strip.daily ? WeatherFormat.date(modelData) : WeatherFormat.hour(modelData)
                readonly property string temperature: strip.daily
                    ? qsTr("%1 / %2").arg(WeatherFormat.temperature(modelData.high, strip.units))
                        .arg(WeatherFormat.temperature(modelData.low, strip.units))
                    : WeatherFormat.temperature(modelData.temp, strip.units)
                readonly property bool hasOdds: Number.isFinite(modelData.probability)
                readonly property string precipitation: hasOdds ? WeatherFormat.percent(modelData.probability)
                    : WeatherFormat.precipitation(modelData.precip, strip.units)

                width: list.step - list.spacing
                height: list.height - 14
                // Software-rendered Shapes can paint outside a Flickable's clip.
                // Cull cached cells directly, since a layer can go blank at high DPI.
                opacity: GraphicsInfo.api !== GraphicsInfo.Software
                    || (x + width > list.contentX + 0.5 && x < list.contentX + list.width - 0.5) ? 1 : 0
                focusPolicy: Qt.NoFocus
                checked: selectedHour
                Accessible.name: [strip.daily ? "" : WeatherFormat.date(modelData), timeLabel, modelData.abbreviation,
                    WeatherFormat.condition(modelData),
                    temperature, hasOdds ? qsTr("Precipitation chance %1").arg(precipitation)
                        : qsTr("Precipitation %1").arg(precipitation),
                    modelData.partial ? qsTr("Partial day") : ""].filter(Boolean).join(", ")
                Accessible.checked: selectedHour
                onClicked: {
                    list.forceActiveFocus(Qt.MouseFocusReason);
                    strip.select(index);
                }
                background: ControlSurface {
                    radius: ControlMetrics.fieldRadius
                    focused: list.activeFocus && hour.index === Math.max(0, strip.selected)
                    hovered: hour.hovered
                    pressed: hour.down
                    flat: !hour.selectedHour
                    restingColor: ShellTheme.overlay(strip.accent, 0.13, ShellTheme.canvas)
                }
                ToolTip.text: Accessible.name
                ToolTip.visible: !strip.daily && (hovered || (list.activeFocus && selectedHour))
                ToolTip.delay: 600
                contentItem: Loader {
                    sourceComponent: strip.daily ? dailyCell : hourlyCell
                    Component {
                        id: dailyCell
                        ColumnLayout {
                            spacing: 4
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.maximumWidth: hour.width - 4
                                text: hour.timeLabel
                                textFormat: Text.PlainText
                                color: hour.selectedHour ? strip.accent : ShellTheme.onSurface
                                font.pixelSize: 13
                                fontSizeMode: Text.HorizontalFit
                                minimumPixelSize: 10
                                Accessible.ignored: true
                            }
                            WeatherIcon {
                                Layout.alignment: Qt.AlignHCenter
                                reading: hour.modelData
                                size: 28
                            }
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: hour.temperature
                                Layout.maximumWidth: hour.width - 4
                                fontSizeMode: Text.HorizontalFit
                                minimumPixelSize: 10
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                                color: hour.selectedHour ? strip.accent : ShellTheme.onSurface
                                Accessible.ignored: true
                            }
                            Label {
                                Layout.alignment: Qt.AlignHCenter
                                text: hour.modelData.partial ? qsTr("Partial day") : hour.precipitation
                                font.pixelSize: 12
                                color: strip.accent
                                Accessible.ignored: true
                            }
                        }
                    }
                    Component {
                        id: hourlyCell
                        Item {
                            Label {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                text: hour.index === 0 ? qsTr("Now") : /^12:00\s*PM$/.test(hour.timeLabel) ? qsTr("Noon")
                                    : hour.timeLabel.replace(/:00\s*(?=[AP]M$)/, " ")
                                textFormat: Text.PlainText
                                color: hour.index === Math.max(0, strip.selected) ? strip.accent : ShellTheme.onSurfaceMuted
                                font.pixelSize: 13
                                font.weight: hour.index === Math.max(0, strip.selected) ? Font.DemiBold : Font.Medium
                                fontSizeMode: Text.HorizontalFit
                                minimumPixelSize: 10
                            }
                            WeatherIcon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 29
                                reading: hour.modelData
                                size: 26
                            }
                            Label {
                                width: parent.width
                                y: strip.point(hour.index) - height - 6
                                horizontalAlignment: Text.AlignHCenter
                                text: hour.temperature
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                                color: ShellTheme.onSurface
                            }
                            Canvas {
                                id: graph
                                anchors.fill: parent
                                readonly property int row: hour.index
                                readonly property real center: strip.point(row)
                                readonly property real leftY: strip.point(row - (strip.rtl ? -1 : 1))
                                readonly property real rightY: strip.point(row + (strip.rtl ? -1 : 1))
                                readonly property color ink: strip.accent
                                readonly property color surface: ShellTheme.canvas
                                readonly property bool active: row === Math.max(0, strip.selected)
                                readonly property var hours: strip.rows
                                onHoursChanged: requestPaint()
                                onInkChanged: requestPaint()
                                onSurfaceChanged: requestPaint()
                                onActiveChanged: requestPaint()
                                onPaint: {
                                    const ctx = getContext("2d");
                                    ctx.reset();
                                    if (!Number.isFinite(hours[row]?.temp))
                                        return;
                                    const leftX = Number.isFinite(hours[row - (strip.rtl ? -1 : 1)]?.temp) ? 0 : width / 2;
                                    const rightX = Number.isFinite(hours[row + (strip.rtl ? -1 : 1)]?.temp) ? width : width / 2;
                                    const start = leftX === 0 ? (leftY + center) / 2 : center;
                                    const end = rightX === width ? (rightY + center) / 2 : center;
                                    ctx.beginPath();
                                    ctx.moveTo(leftX, start);
                                    if (leftX === 0) ctx.quadraticCurveTo(width / 4, center, width / 2, center);
                                    if (rightX === width) ctx.quadraticCurveTo(width * 0.75, center, rightX, end);
                                    ctx.strokeStyle = ink;
                                    ctx.lineWidth = 2;
                                    ctx.stroke();
                                    ctx.lineTo(rightX, height);
                                    ctx.lineTo(leftX, height);
                                    ctx.closePath();
                                    const fade = ctx.createLinearGradient(0, 92, 0, height);
                                    fade.addColorStop(0, Qt.alpha(ink, 0.2));
                                    fade.addColorStop(1, Qt.alpha(ink, 0));
                                    ctx.fillStyle = fade;
                                    ctx.fill();
                                    ctx.beginPath();
                                    ctx.arc(width / 2, center, active ? 4.7 : 3.3, 0, 2 * Math.PI);
                                    ctx.strokeStyle = active ? surface : ink;
                                    ctx.fillStyle = active ? ink : surface;
                                    ctx.fill();
                                    ctx.stroke();
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
