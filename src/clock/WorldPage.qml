pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellScrollView {
    id: page
    required property var world
    required property var weather
    readonly property var cities: world.cities
    readonly property string query: search.text.trim()
    readonly property var matches: visible && (query.length >= 2 || (!query && !cities.length))
        ? world.search(query) : []
    readonly property bool observing: visible && world.showWeather && cities.length > 0
    clip: true
    contentWidth: availableWidth
    stableGutter: true
    revealFocus: true

    function select(place) {
        if (world.add(place))
            search.clear();
    }

    function offset(minutes) {
        if (!minutes)
            return qsTr("Same time");
        const hours = Math.floor(Math.abs(minutes) / 60);
        const part = Math.abs(minutes) % 60;
        const distance = part ? qsTr("%1 h %2 min").arg(hours).arg(part) : qsTr("%1 h").arg(hours);
        return minutes > 0 ? qsTr("%1 ahead").arg(distance) : qsTr("%1 behind").arg(distance);
    }

    function when(delta) {
        if (delta === 0)
            return qsTr("Today");
        if (delta === -1)
            return qsTr("Yesterday");
        if (delta === 1)
            return qsTr("Tomorrow");
        return delta < 0 ? qsTr("Two days ago") : qsTr("In two days");
    }

    TimeClock {
        id: ticker
        running: page.visible && page.cities.length > 0
    }

    Loader {
        active: page.observing
        sourceComponent: Item {
            Component.onCompleted: page.weather.subscribeCached()
            Component.onDestruction: page.weather.unsubscribeCached()
        }
    }

    Shortcut {
        sequences: [StandardKey.Find]
        enabled: page.visible && page.enabled
        onActivated: {
            search.forceActiveFocus(Qt.ShortcutFocusReason);
            search.selectAll();
        }
    }

    component Hand: Rectangle {
        anchors.bottom: parent.verticalCenter
        anchors.horizontalCenter: parent.horizontalCenter
        radius: width / 2
        transformOrigin: Item.Bottom
    }

    component Face: Rectangle {
        id: face
        required property int minutes
        required property bool night
        implicitWidth: 86
        implicitHeight: implicitWidth
        color: night ? ShellTheme.well : ShellTheme.primaryContainer
        border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outline
        readonly property color ink: night ? ShellTheme.onSurface : ShellTheme.primaryContainerForeground
        radius: width / 2
        Repeater {
            model: 12
            Rectangle {
                id: tick
                required property int index
                x: face.radius - width / 2
                y: 6
                width: index % 3 === 0 ? 2 : 1
                height: index % 3 === 0 ? 7 : 4
                color: face.ink
                transform: Rotation {
                    origin.x: tick.width / 2
                    origin.y: face.radius - 6
                    angle: tick.index * 30
                }
            }
        }
        Hand { color: face.ink; width: 4; height: 19; rotation: (face.minutes % 720) / 2 }
        Hand { color: face.ink; width: 2; height: 29; rotation: (face.minutes % 60) * 6 }
        Rectangle {
            anchors.centerIn: parent
            width: 6
            height: width
            radius: width / 2
            color: face.ink
        }
    }

    ColumnLayout {
        width: page.availableWidth
        spacing: 10

        GridLayout {
            columns: page.availableWidth < 590 ? 1 : 2
            Layout.fillWidth: true
            rowSpacing: 4
            columnSpacing: 12

            ShellSearchField {
                id: search
                objectName: "worldSearch"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                placeholderText: qsTr("Find a city or time zone")
                Accessible.name: placeholderText
                maximumLength: 128
                onAccepted: {
                    if (page.query && page.matches.length)
                        page.select(page.matches[0]);
                }
            }
            RowLayout {
                Layout.fillWidth: page.availableWidth < 590
                spacing: 10
                ShellSwitch {
                    objectName: "worldAnalog"
                    text: qsTr("Analog")
                    checked: page.world.analog
                    onToggled: {
                        if (!page.world.setAnalog(checked))
                            checked = Qt.binding(() => page.world.analog);
                    }
                }
                ShellSwitch {
                    objectName: "worldWeather"
                    text: qsTr("Saved weather")
                    enabled: page.cities.length > 0
                    checked: page.world.showWeather
                    onToggled: {
                        if (!page.world.setWeather(checked))
                            checked = Qt.binding(() => page.world.showWeather);
                    }
                }
            }
        }

        Label {
            objectName: "worldWeatherNote"
            visible: page.observing
            Layout.fillWidth: true
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            text: qsTr("Shows cached forecasts for matching cities while Weather is running. Clock never requests a forecast.")
        }

        Label {
            objectName: "worldError"
            Layout.fillWidth: true
            text: page.world.error
            textFormat: Text.PlainText
            visible: !!text
            color: ShellTheme.error
            wrapMode: Text.Wrap
        }

        Label {
            visible: !!text
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: page.query.length >= 2 && !page.matches.length ? qsTr("No matching city or time zone.")
                : !page.query && !page.cities.length ? qsTr("Add a city to compare it with your local time.") : ""
            color: ShellTheme.onSurfaceMuted
        }

        Repeater {
            model: page.matches
            delegate: ShellItemDelegate {
                required property int index
                required property var modelData
                objectName: "worldAdd" + index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                readonly property bool added: page.cities.some(p => p.id === modelData.id)
                enabled: !added
                text: added ? qsTr("%1 added").arg(modelData.label) : qsTr("+  %1").arg(modelData.label)
                onClicked: page.select(modelData)
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: Math.max(1, Math.min(3, Math.floor(page.availableWidth / 355)))
            columnSpacing: 12
            rowSpacing: 12
            uniformCellWidths: true

            Repeater {
                model: page.cities
                delegate: Pane {
                    id: card
                    required property int index
                    required property var modelData
                    readonly property var reading: page.world.reading(index, ticker.now)
                    readonly property var forecast: page.observing ? page.weather.cached?.[modelData.id] : null
                    readonly property bool hasTemperature: Number.isFinite(forecast?.current?.temp)
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                    padding: 16
                    background: ShellSectionBackground {}
                    contentItem: ColumnLayout {
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Face {
                                visible: page.world.analog && card.reading.minutes !== undefined
                                objectName: "worldFace" + card.index
                                minutes: card.reading.minutes ?? 0
                                night: card.reading.day === false
                            }

                            ColumnLayout {
                                spacing: 4
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        objectName: "worldName" + card.index
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: card.modelData.name
                                        textFormat: Text.PlainText
                                        color: ShellTheme.onSurface
                                        font.weight: Font.DemiBold
                                        font.pixelSize: 18
                                        elide: Text.ElideRight
                                    }
                                    WeatherIcon {
                                        visible: card.reading.day !== undefined
                                        reading: ({icon: "clear", isDay: card.reading.day})
                                    }
                                }

                                Label {
                                    objectName: "worldTime" + card.index
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    font.pixelSize: page.world.analog ? 22 : 32
                                    fontSizeMode: Text.HorizontalFit
                                    minimumPixelSize: 16
                                    font.features: ({tnum: 1})
                                    color: ShellTheme.accentText
                                    text: card.reading.minutes === undefined ? "—" : ShellTime.formatMinutes(card.reading.minutes)
                                }

                                Label {
                                    objectName: "worldDay" + card.index
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: card.reading.days === undefined ? qsTr("Time unavailable")
                                        : page.when(card.reading.days) + " · " + page.offset(card.reading.offset)
                                    color: ShellTheme.onSurfaceMuted
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            wrapMode: Text.Wrap
                            text: [card.modelData.label, card.reading.abbreviation,
                                   WeatherFormat.date(card.reading)].filter(Boolean).join(" · ")
                            textFormat: Text.PlainText
                            color: ShellTheme.onSurfaceMuted
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            visible: card.hasTemperature
                            WeatherIcon { reading: card.forecast?.current }
                            Label {
                                objectName: "worldForecast" + card.index
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: !card.hasTemperature ? "" : [
                                    WeatherFormat.temperature(card.forecast.current.temp, card.forecast.units, true),
                                    WeatherFormat.condition(card.forecast.current),
                                    WeatherFormat.source(card.forecast.provider),
                                    card.forecast.stale ? qsTr("Out of date") : ""
                                ].filter(Boolean).join(" · ")
                                textFormat: Text.PlainText
                                color: ShellTheme.onSurface
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            ShellButton {
                                objectName: "worldUp" + card.index
                                text: qsTr("Up")
                                Accessible.name: qsTr("Move %1 up").arg(card.modelData.name)
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                enabled: card.index > 0
                                onClicked: page.world.move(card.index, -1)
                            }
                            ShellButton {
                                objectName: "worldDown" + card.index
                                text: qsTr("Down")
                                Accessible.name: qsTr("Move %1 down").arg(card.modelData.name)
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                enabled: card.index < page.cities.length - 1
                                onClicked: page.world.move(card.index, 1)
                            }
                            ShellButton {
                                objectName: "worldRemove" + card.index
                                text: qsTr("Remove")
                                Accessible.name: qsTr("Remove %1").arg(card.modelData.name)
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                flat: true
                                onClicked: page.world.remove(card.index)
                            }
                        }
                    }
                }
            }
        }
    }
}
