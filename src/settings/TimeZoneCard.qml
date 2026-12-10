pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    required property var zones
    required property TimeFormatter displayFormatter
    required property date now
    property string selection: ""
    property bool approximate: false
    readonly property bool previewing: selection.length > 0
    readonly property bool canChange: zones.systemAvailable && zones.automaticAvailable && !zones.busy
        && zones.automaticStatus !== "applying"
    readonly property bool hasFix: zones.automatic && zones.hasLocation
    readonly property var place: {
        const revision = zones.revision;
        const tick = now;
        return zones.preview(selection || zones.currentZone);
    }
    readonly property string status: zones.automaticStatus
    readonly property bool needsApproval: zones.automatic && status === "confirmation-required"
        && zones.proposedZone.length > 0
    readonly property bool retryable: ["denied", "unavailable", "stale", "inaccurate", "ambiguous", "failed"].includes(status)

    objectName: "timeZoneCard"
    implicitWidth: 560
    padding: width < 420 ? 14 : 22
    background: Rectangle { color: ShellTheme.card; radius: 16; border.color: ShellTheme.outline }

    function choose(zone, nearby) {
        if (!zone || zones.busy) return;
        search.clear();
        approximate = nearby;
        selection = zone;
        apply.forceActiveFocus(Qt.OtherFocusReason);
    }
    function clearSelection() {
        selection = "";
        approximate = false;
        search.clear();
    }

    onVisibleChanged: { if (!visible) clearSelection(); }
    Connections {
        target: root.zones
        function onApplied(zoneId) { root.clearSelection(); }
    }

    contentItem: ColumnLayout {
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 3
                Label {
                    text: root.previewing ? qsTr("Time zone preview") : qsTr("Current time zone")
                    color: root.previewing ? ShellTheme.primary : ShellTheme.onSurfaceMuted
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    Accessible.role: Accessible.Heading
                }
                Label {
                    objectName: "timeZoneHeading"
                    Layout.fillWidth: true
                    text: root.place.city ? (root.place.country ? qsTr("%1, %2").arg(root.place.city).arg(root.place.country)
                        : root.place.city) : (root.zones.currentZone || qsTr("Time zone unavailable"))
                    textFormat: Text.PlainText
                    font.pixelSize: 21
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    wrapMode: Text.Wrap
                }
            }
            ColumnLayout {
                spacing: 3
                Label {
                    objectName: "timeZonePreviewTime"
                    Layout.alignment: Qt.AlignRight
                    text: {
                        const revision = root.displayFormatter.revision;
                        return root.place.minuteOfDay === undefined ? "" : root.displayFormatter.formatMinutes(root.place.minuteOfDay);
                    }
                    color: ShellTheme.primary
                    font.pixelSize: root.width < 450 ? 21 : 26
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.alignment: Qt.AlignRight
                    text: root.place.offset ?? ""
                    font.pixelSize: 12
                    color: ShellTheme.onSurfaceMuted
                }
            }
        }

        TimeZoneMap {
            id: map
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: implicitHeight
            zoneName: root.place.city ?? ""
            zoneLatitude: root.place.hasCoordinates ? root.place.latitude : NaN
            zoneLongitude: root.place.hasCoordinates ? root.place.longitude : NaN
            detectedLatitude: root.hasFix ? root.zones.latitude : NaN
            detectedLongitude: root.hasFix ? root.zones.longitude : NaN
            interactive: !root.zones.busy
            onPicked: (latitude, longitude) => {
                const choice = root.zones.zoneAt(latitude, longitude);
                root.choose(choice.id, choice.approximate === true);
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            Label {
                objectName: "timeZoneDescription"
                Layout.fillWidth: true
                text: [root.place.date, root.place.id].filter(Boolean).join("  ·  ")
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
                font.pixelSize: 14
            }
            Label {
                objectName: "timeZoneSeason"
                Layout.fillWidth: true
                text: [root.place.season, root.place.nextChange].filter(Boolean).join("  ·  ")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
            Label {
                Layout.fillWidth: true
                text: root.hasFix ? qsTr("The pin marks your approximate location. Select a place on the map to preview its time.")
                    : qsTr("Select a place on the map or search below to preview its time.")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            TextField {
                id: search
                objectName: "timeZoneSearch"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                implicitHeight: 42
                maximumLength: 128
                placeholderText: qsTr("Search city, country or time zone")
                color: ShellTheme.onSurface
                placeholderTextColor: ShellTheme.onSurfaceMuted
                leftPadding: 12
                rightPadding: 12
                background: Rectangle {
                    radius: 9
                    color: ShellTheme.well
                    border.color: search.activeFocus ? ShellTheme.primary : ShellTheme.outline
                    border.width: search.activeFocus ? 2 : 1
                }
                Accessible.name: qsTr("Search time zones")
                enabled: !root.zones.busy
                onTextEdited: { root.selection = ""; root.approximate = false; }
                onAccepted: { if (matches.count) matches.selectCurrent(); }
                Keys.onDownPressed: { if (matches.count) matches.incrementCurrentIndex(); }
                Keys.onUpPressed: { if (matches.count) matches.decrementCurrentIndex(); }
                Keys.onEscapePressed: root.clearSelection()
            }
            Button {
                visible: search.text.length > 0
                text: qsTr("Clear")
                onClicked: root.clearSelection()
            }
        }
        ListView {
            id: matches
            objectName: "timeZoneMatches"
            readonly property bool searching: search.text.trim().length > 0
            visible: searching && count > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(4, count) * 52
            clip: true
            activeFocusOnTab: true
            keyNavigationEnabled: true
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            model: {
                const revision = root.zones.revision;
                return searching ? root.zones.search(search.text.trim()) : [];
            }
            function selectCurrent() {
                if (count > 0) root.choose(model[Math.max(0, currentIndex)].id, false);
            }
            Keys.onReturnPressed: selectCurrent()
            Keys.onEnterPressed: selectCurrent()
            Keys.onEscapePressed: root.clearSelection()
            delegate: ItemDelegate {
                id: option
                required property var modelData
                required property int index
                width: matches.width - 12
                height: 52
                highlighted: ListView.isCurrentItem
                Accessible.name: [modelData.city, modelData.country, modelData.offset, modelData.id].join(", ")
                onClicked: root.choose(modelData.id, false)
                contentItem: RowLayout {
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 1
                        Label {
                            Layout.fillWidth: true
                            text: [option.modelData.city, option.modelData.country].filter(Boolean).join(", ")
                            elide: Text.ElideRight
                            font.weight: Font.Medium
                            textFormat: Text.PlainText
                        }
                        Label {
                            Layout.fillWidth: true
                            text: option.modelData.id
                            font.pixelSize: 12
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                        }
                    }
                    Label { text: option.modelData.offset; font.pixelSize: 13 }
                }
            }
        }
        Label {
            objectName: "timeZoneNoMatches"
            Layout.fillWidth: true
            visible: matches.searching && !matches.count
            text: qsTr("No matching time zone. Try a region or a major city.")
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
        }
        ColumnLayout {
            visible: root.previewing
            Layout.fillWidth: true
            Label {
                objectName: "timeZoneChangeSummary"
                Layout.fillWidth: true
                text: (root.approximate ? qsTr("Nearest city suggestion. Check the zone before applying.") + " " : "")
                    + (root.zones.automatic
                        ? qsTr("Applying turns off automatic selection and sets the time zone for everyone on this computer.")
                        : qsTr("Applying changes the time zone for everyone on this computer."))
                color: ShellTheme.onSurface
                font.pixelSize: 13
                wrapMode: Text.Wrap
            }
            Flow {
                Layout.fillWidth: true
                spacing: 8
                Button {
                    id: apply
                    objectName: "applyTimeZone"
                    text: qsTr("Apply time zone")
                    highlighted: true
                    enabled: root.canChange && !!root.place.id
                        && (root.zones.automatic || root.selection !== root.zones.currentZone)
                    onClicked: root.zones.applyZone(root.selection)
                }
                Button {
                    objectName: "cancelTimeZone"
                    text: qsTr("Cancel")
                    enabled: !root.zones.busy
                    onClicked: root.clearSelection()
                }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: qsTr("Set time zone automatically")
                font.pixelSize: 15
                font.weight: Font.Medium
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
            }
            Switch {
                objectName: "automaticTimeZone"
                Accessible.name: qsTr("Set time zone automatically using location")
                checked: root.zones.automatic
                enabled: root.zones.automaticAvailable && !root.zones.busy && root.status !== "applying"
                    && (checked || root.zones.systemAvailable)
                onClicked: {
                    root.clearSelection();
                    root.zones.setAutomatic(checked);
                    checked = Qt.binding(() => root.zones.automatic);
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("GeoClue may use network services to find your location. HyprShelld checks the zone offline and doesn’t save your location. Changes apply to everyone on this computer.")
            font.pixelSize: 13
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "timeZoneStatus"
            Layout.fillWidth: true
            visible: text.length > 0
            text: {
                if (!root.zones.systemAvailable) return qsTr("System time-zone controls are unavailable. You can still preview zones.")
                if (!root.zones.automaticAvailable) return qsTr("Reconnect the settings service to change time zones.")
                if (root.zones.busy) return qsTr("Waiting for the system…")
                if (!root.zones.automatic) return ""
                switch (root.status) {
                case "locating": return qsTr("Finding your location…")
                case "checking": return qsTr("Checking the detected time zone…")
                case "applying": return qsTr("Updating the system time zone…")
                case "current": return qsTr("Your time zone matches your location.")
                case "denied": return qsTr("Location access was denied. Allow it and try again.")
                case "stale": return qsTr("The location is out of date. Waiting for a new reading.")
                case "inaccurate": return qsTr("The location is too imprecise to set a time zone.")
                case "ambiguous": return qsTr("The location doesn’t identify a single time zone. The current zone is unchanged.")
                case "confirmation-required": return qsTr("Detected %1. Approve this system change to keep automatic selection on.").arg(root.zones.proposedZone)
                case "failed": return qsTr("Couldn’t verify the system time zone. Check it before trying again.")
                default: return qsTr("Location is unavailable. Check GeoClue and your location permissions.")
                }
            }
            color: root.retryable && root.zones.automatic ? ShellTheme.warning : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.StaticText
        }
        Label {
            objectName: "timeZoneError"
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.zones.errorText
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.error
            Accessible.role: Accessible.AlertMessage
        }
        Button {
            objectName: "confirmDetectedZone"
            visible: root.needsApproval && !root.previewing
            enabled: root.canChange && root.hasFix
            highlighted: true
            text: qsTr("Approve detected zone")
            onClicked: root.zones.confirmDetectedZone()
        }
        Button {
            objectName: "timeZoneRetry"
            visible: !root.zones.systemAvailable || !root.zones.automaticAvailable
                || (root.zones.automatic && root.retryable)
            enabled: !root.zones.busy
            text: qsTr("Try again")
            onClicked: {
                if (root.zones.automatic && root.zones.automaticAvailable && root.zones.systemAvailable)
                    root.zones.retryLocation();
                else
                    root.zones.refresh();
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Map by Natural Earth  ·  Time zone boundaries © OpenStreetMap contributors (ODbL)")
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 11
            wrapMode: Text.Wrap
        }
    }
}
