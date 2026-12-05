import QtQuick
import Quickshell
import Quickshell.Wayland

// PanelWindow and margins are supplied by Quickshell's runtime backend.
PanelWindow { // qmllint disable uncreatable-type
    id: root

    property var modelData
    required property var controller
    property bool popoutOpen: false

    screen: modelData
    color: "transparent"
    aboveWindows: true
    exclusionMode: ExclusionMode.Ignore
    implicitHeight: bar.height + 12 + popout.expandedHeight

    WlrLayershell.keyboardFocus: popoutOpen
        ? WlrKeyboardFocus.OnDemand
        : WlrKeyboardFocus.None

    anchors {
        top: true
        left: true
        right: true
    }

    property margins surfaceMargins
    surfaceMargins.top: 12
    surfaceMargins.left: 12
    surfaceMargins.right: 12
    Binding {
        target: root
        property: "margins"
        value: root.surfaceMargins
    }

    surfaceFormat.opaque: false

    Connections {
        target: root.controller

        function onSetPopoutState(screenName, opened) {
            if (screenName === root.modelData.name) {
                root.popoutOpen = opened;
            }
        }
    }

    mask: Region {
        Region {
            item: bar
            radius: 16
        }

        Region {
            item: popout
            radius: 18
        }
    }

    QualificationBar {
        id: bar

        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
        }

        expanded: root.popoutOpen
        screenName: root.modelData.name

        onToggleRequested: root.popoutOpen = !root.popoutOpen
    }

    QualificationPopout {
        id: popout

        anchors {
            top: bar.bottom
            topMargin: 12
            horizontalCenter: parent.horizontalCenter
        }

        width: Math.min(440, root.width)
        expanded: root.popoutOpen

        onCloseRequested: root.popoutOpen = false
    }
}
