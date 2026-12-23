pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root

    property var monitor: null
    property var displaySettings: PrivacyIndicatorWidgetSettings.defaults
    property string edge: "top"
    property bool interactive: true
    property bool keyboardNavigationEnabled: false
    property Item selectedTrigger
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property real length: screenButton.length + microphoneButton.length + cameraButton.length
    readonly property real thickness: Math.max(screenButton.implicitHeight, microphoneButton.implicitHeight,
        cameraButton.implicitHeight)
    signal panelRequested(PrivacyIndicatorButton trigger)

    objectName: "privacyIndicatorStrip"
    implicitWidth: vertical ? thickness : length
    implicitHeight: vertical ? length : thickness

    // Keep each popout anchored to the same button while adjacent indicators come and go.
    component Indicator: PrivacyIndicatorButton {
        id: button
        property real offset: 0
        readonly property real length: root.vertical ? implicitHeight : implicitWidth
        x: root.vertical ? 0 : offset
        y: root.vertical ? offset : 0
        width: root.vertical ? root.width : implicitWidth
        height: root.vertical ? implicitHeight : root.height
        monitor: root.monitor
        displaySettings: root.displaySettings
        edge: root.edge
        enabled: root.interactive && shown
        focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
        selected: root.selectedTrigger === button
        onClicked: if (enabled && shown) root.panelRequested(button)
    }

    Indicator { id: screenButton }
    Indicator {
        id: microphoneButton
        resource: "microphone"
        offset: screenButton.length
    }
    Indicator {
        id: cameraButton
        resource: "camera"
        offset: screenButton.length + microphoneButton.length
    }
}
