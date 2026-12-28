pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

GridLayout {
    id: page
    required property var world
    required property var weather
    required property date now
    signal manage()
    readonly property bool narrow: width < 670
    readonly property bool observing: world.showWeather && world.cities.length > 0
    columns: narrow ? 1 : 2
    rowSpacing: 0
    columnSpacing: 0

    // Solar positions and UTC offsets change slowly. Do not recompute on each second hand tick.
    TimeClock { id: minuteClock; running: page.visible && page.world.cities.length > 0 }
    Loader {
        visible: false
        active: page.observing
        sourceComponent: Item {
            Component.onCompleted: page.weather.subscribeCached()
            Component.onDestruction: page.weather.unsubscribeCached()
        }
    }

    function dayDelta(reading) {
        if (reading.days === undefined)
            return qsTr("Time unavailable");
        const when = [qsTr("Two days ago"), qsTr("Yesterday"), qsTr("Today"),
            qsTr("Tomorrow"), qsTr("In two days")][reading.days + 2];
        const distance = Math.abs(reading.offset);
        const delta = distance % 60
            ? qsTr("%1 h %2 min").arg(Math.floor(distance / 60)).arg(distance % 60)
            : qsTr("%1 h").arg(distance / 60);
        return when + " · " + (reading.offset > 0 ? "+" : reading.offset < 0 ? "−" : "") + delta;
    }

    component Digital: RowLayout {
        id: display
        required property string value
        required property int pixels
        readonly property string suffix: value.match(/\s*([AP]M)$/i)?.[1] ?? ""
        spacing: 4
        Label {
            text: display.suffix ? display.value.slice(0, -display.suffix.length).trim() : display.value
            font.pixelSize: display.pixels
            font.weight: Font.Medium
            font.features: ({tnum: 1})
            Layout.alignment: Qt.AlignBaseline
            color: ShellTheme.onSurface
        }
        Label {
            visible: !!display.suffix
            text: display.suffix
            font.pixelSize: Math.round(display.pixels / 2)
            font.weight: Font.Medium
            Layout.alignment: Qt.AlignBaseline
            color: ShellTheme.onSurfaceMuted
        }
    }

    Rectangle {
        id: panel
        Layout.fillWidth: page.narrow
        Layout.preferredWidth: page.narrow ? 0 : Math.max(245, page.width * 0.48)
        Layout.preferredHeight: page.narrow ? Math.min(186, page.height * 0.47) : 0
        Layout.fillHeight: !page.narrow
        color: ShellTheme.sidebar
        clip: true
        GridLayout {
            anchors.centerIn: parent
            columns: page.narrow ? 2 : 1
            columnSpacing: 24
            rowSpacing: 14
            LocalFace {
                objectName: "clockLocalFace"
                now: page.now
                Layout.alignment: Qt.AlignCenter
                Layout.preferredWidth: Math.max(0, Math.min(
                    page.narrow ? panel.width * 0.38 : panel.width * 0.82,
                    panel.height - (page.narrow ? 24 : 144)))
                Layout.preferredHeight: Layout.preferredWidth
            }
            ColumnLayout {
                Layout.alignment: Qt.AlignCenter
                spacing: 2
                Digital {
                    Layout.alignment: Qt.AlignHCenter
                    value: ShellTime.formatTime(page.now)
                    pixels: page.narrow && ShellTime.showSeconds ? 27 : 32
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 6
                    ShellGlyph { name: "navigation"; size: 14; color: ShellTheme.appAccent("Clock") }
                    Label {
                        Layout.maximumWidth: panel.width * (page.narrow ? 0.4 : 0.8)
                        text: Qt.formatDateTime(page.now, "tttt") || qsTr("Local time")
                        font.pixelSize: 14
                        color: ShellTheme.onSurfaceMuted
                        elide: Text.ElideRight
                    }
                }
            }
        }
        Rectangle {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            width: page.narrow ? parent.width : 1
            height: page.narrow ? 1 : parent.height
            color: ShellTheme.divider
        }
    }

    ShellScrollView {
        id: scroll
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 0
        Layout.minimumHeight: 0
        contentWidth: availableWidth
        revealFocus: true
        stableGutter: true
        horizontalPadding: width < 408 ? 16 : 30
        verticalPadding: page.narrow ? 6 : 14
        clip: true
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 0
            Label {
                visible: !!text
                text: page.world.error
                color: ShellTheme.error
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            Label {
                visible: !page.world.cities.length
                text: qsTr("Add a city to compare it with your local time.")
                color: ShellTheme.onSurfaceMuted
                Layout.fillWidth: true
                Layout.topMargin: 20
                wrapMode: Text.Wrap
            }
            Repeater {
                model: page.world.cities
                delegate: ShellButton {
                    id: city
                    required property int index
                    required property var modelData
                    readonly property var reading: page.world.reading(index, minuteClock.now)
                    readonly property string time: reading.minutes === undefined ? "—" : ShellTime.formatMinutes(reading.minutes)
                    readonly property var forecast: page.observing ? page.weather.cached?.[modelData.id] : null
                    readonly property bool cached: Number.isFinite(forecast?.current?.temp)
                    readonly property int hour: Math.floor((reading.minutes ?? 0) / 60)
                    readonly property bool dawn: reading.day && hour < 9
                    readonly property bool night: reading.day === false
                    readonly property color tint: night ? (hour >= 18 ? ShellTheme.appAccent("Calculator") : ShellTheme.appAccent("Weather"))
                        : dawn ? ShellTheme.appAccent("Clock") : ShellTheme.appAccent("Notepadd")
                    objectName: "worldCity" + index
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: Math.max(implicitContentHeight + 18, page.narrow ? 76 : 96)
                    horizontalPadding: 0
                    verticalPadding: 0
                    flat: true
                    Accessible.name: modelData.name + ", " + time + ", " + page.dayDelta(reading)
                    Accessible.description: qsTr("Manage cities")
                    onClicked: page.manage()
                    contentItem: ColumnLayout {
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 15
                            CityFace {
                                visible: page.world.analog && city.reading.minutes !== undefined
                                minutes: city.reading.minutes ?? 0
                                night: city.night
                            }
                            Rectangle {
                                visible: !page.world.analog && city.reading.day !== undefined
                                implicitHeight: 44
                                implicitWidth: 44
                                radius: width / 2
                                color: ShellTheme.selection(city.tint)
                                ShellGlyph {
                                    anchors.centerIn: parent
                                    name: city.night ? (city.hour >= 18 ? "moon-star" : "moon")
                                        : city.dawn ? "sunrise" : "sun"
                                    color: city.tint
                                    size: 22
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 3
                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: city.modelData.name
                                    textFormat: Text.PlainText
                                    color: ShellTheme.onSurface
                                    font.pixelSize: 16
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: page.dayDelta(city.reading)
                                    color: ShellTheme.onSurfaceMuted
                                    font.pixelSize: 13
                                    wrapMode: Text.Wrap
                                }
                            }
                            Digital { value: city.time; pixels: page.world.analog ? 25 : 28 }
                        }
                        RowLayout {
                            visible: city.cached
                            WeatherIcon { reading: city.forecast?.current }
                            Label {
                                Layout.fillWidth: true
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: !city.cached ? "" : [
                                    WeatherFormat.temperature(city.forecast.current.temp, city.forecast.units, true),
                                    WeatherFormat.condition(city.forecast.current),
                                    WeatherFormat.source(city.forecast.provider),
                                    city.forecast.stale ? qsTr("Out of date") : ""
                                ].filter(Boolean).join(" · ")
                            }
                        }
                    }
                    Rectangle {
                        visible: city.index > 0
                        height: 1
                        width: parent.width
                        color: ShellTheme.divider
                    }
                }
            }
        }
    }
}
