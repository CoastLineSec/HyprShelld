pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellSectionBackground {
    id: strip
    objectName: daily ? "weatherDaily" : "weatherHourly"
    property bool daily: false
    required property var rows
    required property string units
    required property int selected
    signal picked(int index)

    implicitHeight: content.implicitHeight + 20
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
        anchors.margins: 10
        spacing: 5
        RowLayout {
            Layout.fillWidth: true
            Label {
                text: strip.daily ? qsTr("Daily forecast") : qsTr("Hourly forecast")
                Layout.fillWidth: true
                Layout.leftMargin: 6
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
                font.pixelSize: 16
                Accessible.role: Accessible.Heading
            }
            ShellToolButton {
                objectName: strip.daily ? "weatherPreviousDays" : "weatherEarlier"
                text: strip.rtl ? "›" : "‹"
                Accessible.name: strip.daily ? qsTr("Earlier days") : qsTr("Earlier hours")
                font.pixelSize: 23
                enabled: !list.atXBeginning
                onClicked: list.positionViewAtIndex(Math.max(0, list.firstVisible - list.slots), ListView.Beginning)
            }
            ShellToolButton {
                objectName: strip.daily ? "weatherNextDays" : "weatherLater"
                text: strip.rtl ? "‹" : "›"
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
            Layout.preferredHeight: 133
            orientation: ListView.Horizontal
            spacing: 4
            model: strip.rows
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            snapMode: ListView.SnapToItem
            activeFocusOnTab: true
            keyNavigationEnabled: false
            currentIndex: strip.selected
            readonly property int slots: Math.max(1, Math.floor(width / (strip.daily ? 112 : 90)))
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
                    restingColor: ShellTheme.primaryContainer
                }
                contentItem: ColumnLayout {
                    spacing: 4
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.maximumWidth: hour.width - 4
                        text: hour.timeLabel
                        textFormat: Text.PlainText
                        color: hour.selectedHour ? ShellTheme.primaryContainerForeground : ShellTheme.onSurface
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
                        color: hour.selectedHour ? ShellTheme.primaryContainerForeground : ShellTheme.onSurface
                        Accessible.ignored: true
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: hour.modelData.partial ? qsTr("Partial day") : hour.precipitation
                        font.pixelSize: 12
                        color: hour.selectedHour ? ShellTheme.primaryContainerForeground : ShellTheme.accentText
                        Accessible.ignored: true
                    }
                }
            }
        }
    }
}
