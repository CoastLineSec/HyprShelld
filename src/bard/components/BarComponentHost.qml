pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import HyprShelld.UI

BarWidgetRegion {
    id: root

    required property var instances
    required property string outputName
    required property var workspaceSource
    property bool interactive: true
    property bool keyboardNavigationEnabled: false
    property bool animationsEnabled: true

    signal launcherRequested(string outputName)
    signal timeSettingsRequested()
    signal notificationsRequested(Item trigger)
    property Item selectedTrigger

    objectName: "barComponentHost"
    widgetModel: instanceModel
    canShrink: index => root.instances?.[index]?.factory === (root.verticalBar ? "workspace-switcher" : "time")
    onInstancesChanged: scheduleLayout()

    ScriptModel {
        id: instanceModel

        values: Array.from(root.instances || [])
        objectProp: "instanceId"
        comparisonMode: ObjectComparison.Identity
    }

    widgetDelegate: ComponentFactory {
        required property int index
        required property var modelData

        activation: modelData
        outputName: root.outputName
        workspaceSource: root.workspaceSource
        interactive: root.interactive
        keyboardNavigationEnabled:
            root.keyboardNavigationEnabled
        animationsEnabled: root.animationsEnabled
        verticalBar: root.verticalBar
        height: root.height

        onImplicitWidthChanged: root.scheduleLayout()
        onIndexChanged: root.scheduleLayout()
        onLauncherRequested: outputName => {
            root.launcherRequested(outputName);
        }
        onTimeSettingsRequested: root.timeSettingsRequested()
        selectedTrigger: root.selectedTrigger
        onNotificationsRequested: trigger => root.notificationsRequested(trigger)
    }
}
