pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Item {
    id: root

    required property var activation
    required property string outputName
    property bool interactive: true
    property bool keyboardNavigationEnabled: false
    property bool animationsEnabled: true

    signal launcherRequested(string outputName)

    objectName: "launcherButtonComponent"
    implicitWidth: launcherButton.implicitWidth
    implicitHeight: launcherButton.implicitHeight

    LauncherButton {
        id: launcherButton

        anchors.fill: parent
        outputName: root.outputName
        interactive: root.interactive
        keyboardNavigationEnabled: root.keyboardNavigationEnabled
        animationsEnabled: root.animationsEnabled

        onRequested: root.launcherRequested(root.outputName)
    }
}
