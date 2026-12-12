pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property var manual
    required property var request
    required property string instanceId
    required property string planDigest
    required property bool foreground
    readonly property bool prompting: request.status === "prompt"

    property bool editingCity: false
    property bool initialized: false

    function updateContext() {
        if (!initialized) return;
        editingCity = false;
        cityField.text = "";
        if (foreground && instanceId && planDigest)
            manual?.open(instanceId, planDigest);
        else
            manual?.close();
    }
    onInstanceIdChanged: { request?.close(); updateContext(); }
    onPlanDigestChanged: { request?.close(); updateContext(); }
    onForegroundChanged: {
        if (!foreground) request?.close();
        updateContext();
    }
    Component.onCompleted: { initialized = true; updateContext(); }

    Connections {
        target: root.manual
        function onSaved() {
            root.editingCity = false;
            cityField.text = "";
            if (root.foreground)
                editButton.forceActiveFocus(Qt.OtherFocusReason);
        }
    }
    onPromptingChanged: {
        if (prompting && foreground)
            deny.forceActiveFocus(Qt.OtherFocusReason);
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 6

        Label {
            Layout.fillWidth: true
            text: root.prompting ? qsTr("HyprShelld permission") : root.editingCity ? qsTr("Choose a city or region") : qsTr("Approximate location")
            textFormat: Text.PlainText
            font.family: ShellTheme.fontFamily
            font.pixelSize: 18
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
        }

        Label {
            Layout.fillWidth: true
            visible: root.prompting
            text: qsTr("Share your approximate location with %1?")
                .arg(root.request.componentName || root.request.componentId)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            color: ShellTheme.onSurface
        }

        Label {
            Layout.fillWidth: true
            visible: root.prompting
            text: qsTr("Third-party plugin · %1 · v%2").arg(root.request.componentId).arg(root.request.version)
            font.pixelSize: 12
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: ShellTheme.onSurfaceMuted
            Accessible.name: text
        }

        Label {
            Layout.fillWidth: true
            visible: !root.editingCity && !(status === "idle" && root.manual.city)
            readonly property string status: root.request.status
            text: {
                switch (status) {
                case "idle": return qsTr("Use a city or region for this widget.")
                case "waiting": return qsTr("Waiting for the location service…")
                case "prompt": return qsTr("The widget receives a city or region while it is open.")
                case "area": return root.request.area
                case "denied": return qsTr("Access is denied. You can change this in Settings → Components.")
                case "busy": return qsTr("Another location request is open.")
                case "expired": return qsTr("The request expired. You can ask again.")
                default: return qsTr("Approximate location is unavailable.")
                }
            }
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.StaticText
        }

        Label {
            Layout.fillWidth: true
            visible: !root.prompting && !root.editingCity && !!root.manual.city
            text: qsTr("Saved city: %1").arg(root.manual.city)
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: ShellTheme.onSurface
            Accessible.name: text
        }

        ShellTextField {
            id: cityField
            objectName: "manualCityField"
            Layout.fillWidth: true
            visible: root.editingCity
            enabled: root.foreground && !root.manual.busy
            maximumLength: 128
            placeholderText: qsTr("City or region")
            Accessible.name: placeholderText
            onAccepted: { if (saveButton.enabled) saveButton.click(); }
            Keys.onEscapePressed: event => {
                root.editingCity = false;
                cityField.text = "";
                editButton.forceActiveFocus(Qt.OtherFocusReason);
                event.accepted = true;
            }
        }
        Label {
            Layout.fillWidth: true
            visible: !root.prompting && root.manual.failed
            text: root.editingCity ? qsTr("Could not save this city. Try again.") : qsTr("Saved city unavailable.")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.errorContainerForeground
            Accessible.role: Accessible.AlertMessage
        }

        Item { Layout.fillHeight: true }

        ShellButton {
            Layout.fillWidth: true
            visible: !root.prompting && !root.editingCity && root.request.status !== "denied"
            enabled: root.foreground && root.request.status !== "waiting"
            objectName: "locationRequest"
            text: qsTr("Use my approximate location")
            onClicked: root.request.begin(root.instanceId, root.planDigest)
        }

        RowLayout {
            visible: !root.prompting && !root.editingCity && root.request.status !== "waiting"
            Layout.fillWidth: true
            ShellButton {
                id: editButton
                objectName: "editManualCity"
                Layout.fillWidth: true
                enabled: root.foreground && !root.manual.busy
                text: root.manual.city ? qsTr("Change city") : qsTr("Enter a city or region")
                onClicked: {
                    root.request.close();
                    cityField.text = root.manual.city;
                    root.editingCity = true;
                    cityField.forceActiveFocus(Qt.OtherFocusReason);
                    cityField.selectAll();
                }
            }
            ShellButton {
                objectName: "clearManualCity"
                visible: !!root.manual.city
                enabled: root.foreground && !root.manual.busy
                text: qsTr("Clear city")
                onClicked: { root.request.close(); root.manual.save(""); }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.editingCity
            ShellButton {
                id: saveButton
                objectName: "saveManualCity"
                Layout.fillWidth: true
                enabled: root.foreground && !root.manual.busy && cityField.text.trim().length > 0
                text: qsTr("Save city")
                onClicked: root.manual.save(cityField.text)
            }
            ShellButton {
                objectName: "cancelManualCity"
                enabled: !root.manual.busy
                text: qsTr("Cancel")
                onClicked: {
                    root.editingCity = false;
                    cityField.text = "";
                    editButton.forceActiveFocus(Qt.OtherFocusReason);
                }
            }
        }

        ShellButton {
            Layout.fillWidth: true
            visible: root.prompting
            enabled: root.foreground
            objectName: "locationAllowOnce"
            text: qsTr("Allow once")
            onClicked: root.request.respond("once")
        }
        ShellButton {
            Layout.fillWidth: true
            visible: root.prompting
            enabled: root.foreground
            objectName: "locationRemember"
            text: qsTr("Allow while using this version")
            onClicked: root.request.respond("allow-while-using")
        }
        ShellButton {
            id: deny
            Layout.fillWidth: true
            visible: root.prompting
            enabled: root.foreground
            objectName: "locationDeny"
            text: qsTr("Don’t allow")
            onClicked: root.request.respond("deny")
        }
    }
}
