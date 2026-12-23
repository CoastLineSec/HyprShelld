pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: prefs
    objectName: "weatherPreferences"
    required property var weather
    readonly property var snapshot: weather.state
    // A settings activation can arrive before the first service snapshot.
    readonly property var configurationStatus: snapshot.configured
    readonly property bool configured: configurationStatus === true
    readonly property bool editable: weather.available && !saving && !confirming
    property bool saving: false
    property bool confirming: false
    property bool manual: false
    property var chosen: null
    property var matches: []
    property string provider: "met"
    property string units: "metric"
    property string problem: ""
    signal finished(bool changed)

    function reset() {
        provider = snapshot.provider || "met";
        units = snapshot.units || "metric";
        chosen = snapshot.place ?? null;
        manual = false;
        confirming = false;
        problem = "";
        query.clear();
        matches = [];
        latitude.clear();
        longitude.clear();
    }

    function selectPlace(place) {
        chosen = place;
        matches = [];
        query.clear();
        save.forceActiveFocus(Qt.TabFocusReason);
    }

    function updateMatches() {
        const term = query.text.trim();
        matches = term.length >= 2 ? weather.search(term) : [];
        results.currentIndex = matches.length > 0 ? 0 : -1;
    }

    function resolve() {
        const number = /^[-+]?(?:[0-9]+(?:[.,][0-9]+)?|[.,][0-9]+)$/;
        const lat = latitude.text.trim();
        const lon = longitude.text.trim();
        if (!number.test(lat) || !number.test(lon))
            return null;
        const a = Number(lat.replace(",", "."));
        const b = Number(lon.replace(",", "."));
        return Math.abs(a) <= 90 && Math.abs(b) <= 180 ? weather.place(a, b) : null;
    }

    readonly property var target: manual ? resolve() : chosen
    readonly property bool valid: !!target?.label && (manual || !query.text.trim())
    readonly property string source: WeatherFormat.source(provider)

    Component.onCompleted: {
        reset();
        query.forceActiveFocus(Qt.OtherFocusReason);
    }
    Connections {
        target: prefs.weather
        function onConfigurationFinished(ok) {
            if (!prefs.saving)
                return;
            prefs.saving = false;
            if (ok)
                prefs.finished(true);
            else
                prefs.problem = prefs.weather.error || qsTr("Could not save your weather settings. Try again.");
        }
    }
    Keys.onEscapePressed: {
        if (confirming)
            confirming = false;
        else if (configured && !saving)
            finished(false);
    }

    component Note: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
        font.pixelSize: 13
    }
    component Heading: Note {
        Accessible.role: Accessible.Heading
        font.pixelSize: 16
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: prefs.width < 540 ? 12 : 20
        spacing: 12
        Heading {
            text: prefs.configured ? qsTr("Weather settings") : qsTr("Choose your forecast")
            font.pixelSize: 22
        }
        ShellScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            contentWidth: availableWidth
            clip: true
            stableGutter: true
            revealFocus: true

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 12
                GridLayout {
                    columns: width < 670 ? 1 : 2
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    columnSpacing: 12
                    rowSpacing: 12
                    enabled: prefs.editable
                    ShellSectionBackground {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: 1
                        Layout.alignment: Qt.AlignTop
                        implicitHeight: location.implicitHeight + 32

                        ColumnLayout {
                            id: location
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 10
                            Heading { text: qsTr("Location") }
                            ShellChoice {
                                objectName: "weatherLocationMode"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                model: [qsTr("City"), qsTr("Coordinates")]
                                currentIndex: prefs.manual ? 1 : 0
                                Accessible.name: qsTr("Choose location by")
                                onActivated: index => { prefs.manual = index === 1; }
                            }
                            ShellSearchField {
                                id: query
                                objectName: "weatherCity"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                visible: !prefs.manual
                                placeholderText: qsTr("Search cities offline")
                                Accessible.name: placeholderText
                                maximumLength: 100
                                onTextEdited: prefs.updateMatches()
                                Keys.onDownPressed: if (results.count) results.incrementCurrentIndex()
                                Keys.onUpPressed: if (results.count) results.decrementCurrentIndex()
                                onAccepted: {
                                    if (results.currentIndex >= 0)
                                        prefs.selectPlace(prefs.matches[results.currentIndex]);
                                }
                            }
                            ListView {
                                id: results
                                objectName: "weatherMatches"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.preferredHeight: Math.min(4, count) * 48
                                visible: !prefs.manual && count > 0
                                clip: true
                                model: prefs.matches
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: ShellScrollBar {}
                                Keys.onReturnPressed: if (currentIndex >= 0) prefs.selectPlace(prefs.matches[currentIndex])
                                delegate: ShellItemDelegate {
                                    id: result
                                    required property int index
                                    required property var modelData
                                    objectName: "weatherPlace" + index
                                    width: results.width - 12
                                    height: 48
                                    focusPolicy: Qt.NoFocus
                                    Accessible.name: modelData.label
                                    highlighted: results.currentIndex === index
                                    contentItem: Label {
                                        text: result.modelData.label
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 2
                                        elide: Text.ElideRight
                                        color: ShellTheme.onSurface
                                    }
                                    onClicked: prefs.selectPlace(modelData)
                                }
                            }
                            Note {
                                visible: !prefs.manual && !results.count && query.text.trim().length >= 2
                                text: qsTr("No matching city. Try another spelling or enter coordinates.")
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                visible: prefs.manual
                                ShellTextField {
                                    id: latitude
                                    objectName: "weatherLatitude"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    placeholderText: qsTr("Latitude")
                                    Accessible.name: placeholderText
                                    maximumLength: 16
                                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                                }
                                ShellTextField {
                                    id: longitude
                                    objectName: "weatherLongitude"
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    placeholderText: qsTr("Longitude")
                                    Accessible.name: placeholderText
                                    maximumLength: 16
                                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                                }
                            }
                            Note {
                                visible: prefs.manual && !prefs.valid
                                text: qsTr("Enter latitude from −90 to 90 and longitude from −180 to 180 in decimal degrees.")
                            }
                            Heading {
                                objectName: "weatherChosen"
                                visible: prefs.valid
                                text: prefs.target?.label ?? ""
                            }
                            Note {
                                visible: prefs.valid
                                text: prefs.target?.zone || ""
                            }
                        }
                    }

                    ShellSectionBackground {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.minimumWidth: 0
                        Layout.alignment: Qt.AlignTop
                        implicitHeight: options.implicitHeight + 32
                        ColumnLayout {
                            id: options
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 10
                            Heading { text: qsTr("Forecast provider") }
                            ShellChoice {
                                objectName: "weatherProvider"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                model: [WeatherFormat.source("met"), WeatherFormat.source("openmeteo")]
                                currentIndex: prefs.provider === "openmeteo" ? 1 : 0
                                Accessible.name: qsTr("Forecast provider")
                                onActivated: index => { prefs.provider = index === 1 ? "openmeteo" : "met"; }
                            }
                            Note {
                                objectName: "weatherDisclosure"
                                text: qsTr("Weather stores this place on your computer. When updates are on, it sends the selected coordinates to %1. The provider can also see your IP address.").arg(prefs.source)
                            }
                            Note {
                                visible: prefs.provider === "openmeteo"
                                text: qsTr("The free Open-Meteo service is for noncommercial use and has request limits.")
                            }
                            Heading { text: qsTr("Units") }
                            ShellChoice {
                                objectName: "weatherUnits"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                model: [qsTr("Metric · °C"), qsTr("Imperial · °F")]
                                currentIndex: prefs.units === "imperial" ? 1 : 0
                                Accessible.name: qsTr("Weather units")
                                onActivated: index => { prefs.units = index === 1 ? "imperial" : "metric"; }
                            }
                        }
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: prefs.configured && !prefs.confirming
                    enabled: prefs.editable
                    spacing: 8
                    ShellButton {
                        objectName: "weatherPause"
                        text: prefs.snapshot.paused ? qsTr("Resume updates") : qsTr("Pause updates")
                        onClicked: prefs.weather.setPaused(!prefs.snapshot.paused)
                    }
                    ShellButton {
                        objectName: "weatherForget"
                        text: qsTr("Forget location…")
                        onClicked: {
                            prefs.confirming = true;
                            keep.forceActiveFocus(Qt.TabFocusReason);
                        }
                    }
                }
                Note {
                    visible: prefs.confirming
                    text: qsTr("Remove %1 and its saved forecast from this computer?").arg(prefs.snapshot.place?.label ?? "")
                }
                Note {
                    objectName: "weatherProblem"
                    visible: text.length > 0
                    text: prefs.problem || prefs.weather.error || (!prefs.weather.available ? qsTr("Waiting for the weather service…") : "")
                    color: ShellTheme.error
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            ShellToolButton {
                id: keep
                objectName: "weatherCancel"
                visible: prefs.configured
                enabled: !prefs.saving
                text: prefs.confirming ? qsTr("Keep location") : qsTr("Cancel")
                onClicked: {
                    if (prefs.confirming)
                        prefs.confirming = false;
                    else
                        prefs.finished(false);
                }
            }
            ShellButton {
                id: save
                objectName: "weatherApply"
                text: prefs.confirming ? qsTr("Forget") : prefs.configured ? qsTr("Apply") : qsTr("Show forecast")
                highlighted: !prefs.confirming
                enabled: prefs.weather.available && !prefs.saving && (prefs.confirming || prefs.valid)
                onClicked: {
                    if (prefs.confirming) {
                        prefs.confirming = false;
                        prefs.weather.forget();
                        return;
                    }
                    prefs.saving = true;
                    prefs.problem = "";
                    prefs.weather.configure(prefs.target, prefs.provider, prefs.units);
                }
            }
        }
    }

    onConfigurationStatusChanged: {
        if (!saving && configurationStatus !== undefined)
            reset();
    }
}
