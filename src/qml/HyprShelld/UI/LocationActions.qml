pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client

RowLayout {
    id: actions

    required property string destination
    property bool localAddress: false
    property var settings: ConfigClient
    property var maps: Maps
    readonly property string provider: settings.mapProviderSupported
        && (settings.mapProvider === "apple" || settings.mapProvider === "google")
        ? settings.mapProvider : "ask"
    readonly property bool mappable: destination.length > 0 && maps.canOpen(destination)
    // A free-form event or address may include instructions or a private unit number.
    readonly property bool reviewRequired: !localAddress || !/\d/.test(destination)
        || !destination.includes(",") || destination.length > 200
        || /[\n\r@#;]|\b(?:apt|apartment|suite|unit|floor|code|gate|room)\b/i.test(destination)

    visible: destination.trim().length > 0
    spacing: 6
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    onDestinationChanged: {
        review.active = false;
        copied.stop();
    }
    onVisibleChanged: if (!visible) review.active = false
    onEnabledChanged: if (!enabled) review.active = false

    function show(directions: bool) {
        if (!enabled || !visible || !mappable || review.active)
            return;
        review.directions = directions;
        review.openFailed = false;
        if (!reviewRequired && provider !== "ask") {
            if (maps.open(provider, destination.trim(), directions))
                return;
            review.openFailed = true;
        }
        review.active = true;
    }

    component Action: ShellButton {
        Layout.minimumWidth: 0
        implicitWidth: implicitContentWidth + leftPadding + rightPadding + 4
        implicitHeight: ControlMetrics.precise ? 32 : 37
    }

    Timer { id: copied; interval: 1600 }
    Action {
        objectName: "locationCopy"
        text: copied.running ? qsTr("Copied") : qsTr("Copy")
        Accessible.name: qsTr("Copy location")
        onClicked: {
            actions.maps.copy(actions.destination);
            copied.restart();
        }
    }
    Action {
        objectName: "locationView"
        visible: actions.mappable
        text: qsTr("View map")
        onClicked: actions.show(false)
    }
    Action {
        objectName: "locationDirections"
        visible: actions.mappable
        text: qsTr("Directions")
        onClicked: actions.show(true)
    }
    Item { Layout.fillWidth: true }

    Loader {
        id: review
        property bool directions: false
        property bool openFailed: false
        active: false
        visible: false
        sourceComponent: ShellAppDialog {
            id: dialog
            objectName: "locationDialog"
            property bool waiting: false
            property bool saveFailed: false
            property string provider: ""
            readonly property string launchError: qsTr("Unable to open the map. Check the destination and your default browser or copy the location.")
            property string error: review.openFailed ? launchError : ""
            readonly property bool choosing: actions.provider === "ask" || saveFailed

            parent: Overlay.overlay
            anchors.centerIn: parent
            modal: true
            focus: true
            width: Math.min(480, parent ? parent.width - 24 : 480)
            height: Math.min(parent ? parent.height - 24 : 480,
                implicitHeaderHeight + implicitFooterHeight + topPadding + bottomPadding + fields.implicitHeight + 6)
            title: choosing ? qsTr("Choose your map")
                : review.directions ? qsTr("Review directions") : qsTr("Review location")
            closePolicy: waiting ? Popup.NoAutoClose : Popup.CloseOnEscape
            Component.onCompleted: {
                provider = actions.provider === "ask" ? "" : actions.provider;
                destinationEdit.text = actions.destination.trim();
                open();
            }
            onClosed: review.active = false

            function launch() {
                if (!visible || !actions.visible || !actions.enabled || !review.active)
                    return;
                if (actions.maps.open(provider, destinationEdit.text.trim(), review.directions))
                    close();
                else
                    error = launchError;
            }

            function confirm() {
                if (!provider || !actions.maps.canOpen(destinationEdit.text) || waiting)
                    return;
                if (choosing && remember.visible && remember.checked) {
                    waiting = true;
                    actions.settings.setMapProvider(provider);
                } else {
                    launch();
                }
            }

            Connections {
                target: actions.settings
                function onMapProviderSaveFinished(ok) {
                    if (!dialog.waiting)
                        return;
                    dialog.waiting = false;
                    if (ok) {
                        dialog.launch();
                    } else {
                        dialog.saveFailed = true;
                        dialog.error = qsTr("Your choice could not be saved. You can still open this location once.");
                    }
                }
            }
            Connections {
                target: actions
                function onProviderChanged() {
                    if (!dialog.waiting && !dialog.saveFailed)
                        dialog.close();
                }
            }

            contentItem: ShellScrollView {
                id: scroll
                clip: true
                stableGutter: true
                revealFocus: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    id: fields
                    width: scroll.availableWidth
                    spacing: ControlMetrics.panelGap
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        wrapMode: Text.Wrap
                        text: qsTr("Only the destination below will be sent to the map service. Remove private details before opening.")
                        color: ShellTheme.onSurface
                    }
                    ShellTextArea {
                        id: destinationEdit
                        objectName: "locationDestination"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.minimumHeight: 70
                        enabled: !dialog.waiting
                        Accessible.name: qsTr("Destination")
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !dialog.choosing
                        color: ShellTheme.accentText
                        font.weight: Font.DemiBold
                        text: dialog.provider === "apple" ? qsTr("Apple Maps") : qsTr("Google Maps")
                    }
                    ShellRadioButton {
                        objectName: "locationApple"
                        text: qsTr("Apple Maps")
                        visible: dialog.choosing
                        enabled: !dialog.waiting
                        checked: dialog.provider === "apple"
                        onClicked: dialog.provider = "apple"
                    }
                    ShellRadioButton {
                        objectName: "locationGoogle"
                        text: qsTr("Google Maps")
                        visible: dialog.choosing
                        enabled: !dialog.waiting
                        checked: dialog.provider === "google"
                        onClicked: dialog.provider = "google"
                    }
                    ShellCheckBox {
                        id: remember
                        objectName: "locationRemember"
                        visible: dialog.choosing && actions.settings.mapProviderSupported && !dialog.saveFailed
                        enabled: !dialog.waiting
                        text: qsTr("Remember across HyprShelld")
                        checked: true
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: !actions.maps.canOpen(destinationEdit.text) ? qsTr("Enter a short address or valid coordinates without links.")
                            : dialog.error || (!actions.settings.mapProviderSupported
                            ? qsTr("Settings is unavailable. This choice applies once.") : "")
                        visible: !!text
                        wrapMode: Text.Wrap
                        color: dialog.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
                    }
                }
            }
            footer: RowLayout {
                Item { Layout.fillWidth: true }
                ShellButton {
                    objectName: "locationCancel"
                    text: qsTr("Cancel")
                    enabled: !dialog.waiting
                    onClicked: dialog.reject()
                }
                ShellButton {
                    objectName: "locationOpen"
                    Layout.rightMargin: dialog.padding
                    Layout.topMargin: 6
                    Layout.bottomMargin: dialog.padding
                    enabled: !!dialog.provider && actions.maps.canOpen(destinationEdit.text) && !dialog.waiting
                    text: dialog.saveFailed ? qsTr("Open once")
                        : review.directions ? qsTr("Get directions") : qsTr("Open")
                    highlighted: true
                    onClicked: dialog.confirm()
                }
            }
        }
    }
}
