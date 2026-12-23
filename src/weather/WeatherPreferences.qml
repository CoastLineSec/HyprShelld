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
    readonly property var places: snapshot.places ?? []
    readonly property bool editable: weather.available && !saving && !confirming && !locating
    property bool saving: false
    property bool locating: false
    property bool locationPending: false
    property string action: ""
    readonly property bool confirming: action.length > 0
    property var removing: null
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
        action = "";
        problem = "";
        query.clear();
        matches = [];
        latitude.clear();
        longitude.clear();
    }

    function selectPlace(place) {
        manual = false;
        chosen = place;
        matches = [];
        query.clear();
        save.forceActiveFocus(Qt.TabFocusReason);
    }

    function confirm(actionName, place = null) {
        action = actionName;
        removing = place;
        problem = "";
        keep.forceActiveFocus(Qt.TabFocusReason);
    }

    function apply() {
        const request = action;
        action = "";
        problem = "";
        switch (request) {
        case "locate":
            locationPending = true;
            locating = true;
            weather.locate();
            break;
        case "remove":
            weather.removePlace(removing.id);
            break;
        case "clear":
            weather.clearCache();
            break;
        default:
            saving = true;
            weather.configure(target, provider, units);
        }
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
        function onLocated(place, error) {
            prefs.locationPending = false;
            if (!prefs.locating)
                return;
            prefs.locating = false;
            if (!place?.label || error)
                prefs.problem = error || qsTr("Location unavailable. Search for a city or enter coordinates.");
            else
                prefs.selectPlace(place);
        }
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
            action = "";
        else if (locating)
            locating = false;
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
                            ShellToolButton {
                                objectName: "weatherLocate"
                                enabled: !prefs.locationPending
                                text: qsTr("Use approximate location…")
                                onClicked: prefs.confirm("locate")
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
                        objectName: "weatherClear"
                        text: qsTr("Clear cache…")
                        onClicked: prefs.confirm("clear")
                    }
                }
                Heading {
                    visible: prefs.places.length > 0
                    text: qsTr("Saved places")
                }
                Repeater {
                    model: prefs.places
                    delegate: RowLayout {
                        id: saved
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true
                        enabled: prefs.editable
                        spacing: 4
                        ShellItemDelegate {
                            objectName: "weatherSaved" + saved.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: saved.modelData.label
                            highlighted: prefs.target?.id === saved.modelData.id
                            Accessible.name: qsTr("Select %1").arg(text)
                            Accessible.selected: highlighted
                            contentItem: Note {
                                text: saved.modelData.label
                                color: ShellTheme.onSurface
                            }
                            onClicked: prefs.selectPlace(saved.modelData)
                        }
                        ShellToolButton {
                            objectName: "weatherUp" + saved.index
                            visible: prefs.places.length > 1
                            text: "↑"
                            enabled: saved.index > 0
                            Accessible.name: qsTr("Move %1 up").arg(saved.modelData.label)
                            onClicked: prefs.weather.movePlace(saved.modelData.id, -1)
                        }
                        ShellToolButton {
                            objectName: "weatherDown" + saved.index
                            visible: prefs.places.length > 1
                            text: "↓"
                            enabled: saved.index + 1 < prefs.places.length
                            Accessible.name: qsTr("Move %1 down").arg(saved.modelData.label)
                            onClicked: prefs.weather.movePlace(saved.modelData.id, 1)
                        }
                        ShellToolButton {
                            objectName: "weatherRemove" + saved.index
                            text: qsTr("Remove…")
                            Accessible.name: qsTr("Remove %1").arg(saved.modelData.label)
                            onClicked: prefs.confirm("remove", saved.modelData)
                        }
                    }
                }
            }
        }
        Note {
            objectName: "weatherConfirmation"
            visible: text.length > 0
            text: {
                if (prefs.action === "locate")
                    return qsTr("Ask the system for an approximate location once? Review the result before sending it to the weather provider.");
                if (prefs.action === "remove")
                    return qsTr("Remove %1 and its saved forecast from this computer?").arg(prefs.removing?.label ?? "");
                if (prefs.action === "clear")
                    return qsTr("Remove downloaded forecasts while keeping saved locations?");
                return prefs.locating ? qsTr("Finding your approximate location…") : "";
            }
        }
        Note {
            objectName: "weatherProblem"
            visible: text.length > 0 && !prefs.confirming
            text: prefs.problem || prefs.weather.error || (!prefs.weather.available ? qsTr("Waiting for the weather service…") : "")
            color: ShellTheme.error
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            ShellToolButton {
                id: keep
                objectName: "weatherCancel"
                visible: prefs.configured || prefs.confirming || prefs.locating
                enabled: !prefs.saving
                text: qsTr("Cancel")
                onClicked: {
                    if (prefs.confirming)
                        prefs.action = "";
                    else if (prefs.locating)
                        prefs.locating = false;
                    else
                        prefs.finished(false);
                }
            }
            ShellButton {
                id: save
                objectName: "weatherApply"
                text: {
                    if (prefs.action === "remove") return qsTr("Remove");
                    if (prefs.action === "clear") return qsTr("Clear cache");
                    if (prefs.action === "locate") return qsTr("Allow once");
                    return prefs.configured ? qsTr("Apply") : qsTr("Show forecast");
                }
                highlighted: !prefs.confirming
                enabled: prefs.weather.available && !prefs.saving && !prefs.locating && (prefs.confirming || prefs.valid)
                onClicked: prefs.apply()
            }
        }
    }

    onConfigurationStatusChanged: {
        if (!saving && configurationStatus !== undefined)
            reset();
    }
    onPlacesChanged: {
        if (removing && !places.some(place => place.id === removing.id)) {
            if (action === "remove")
                action = "";
            if (chosen?.id === removing.id)
                chosen = snapshot.place ?? null;
            removing = null;
        }
    }
}
