pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import HyprShelld.UI

BarWidgetRegion {
    id: root

    required property var instances
    required property string outputName
    required property var workspaceSource
    property var media: null
    property var bluetooth: null
    property var systemMonitor: null
    property var network: null
    property string barEdge: verticalBar ? "left" : "top"
    property bool interactive: true
    property bool keyboardNavigationEnabled: false
    property bool animationsEnabled: true

    signal launcherRequested(string outputName)
    signal timeSettingsRequested()
    signal panelRequested(Item trigger, int kind)
    property Item selectedTrigger

    objectName: "barComponentHost"
    widgetModel: instanceModel
    isTray: index => root.instances?.[index]?.factory === "system-tray"
    canShrink: index => {
        const factory = root.instances?.[index]?.factory;
        return root.verticalBar ? factory === "workspace-switcher" : ["time", "media", "active-window"].includes(factory);
    }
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
        media: root.media
        bluetooth: root.bluetooth
        systemMonitor: root.systemMonitor
        network: root.network
        interactive: root.interactive
        keyboardNavigationEnabled:
            root.keyboardNavigationEnabled
        animationsEnabled: root.animationsEnabled
        verticalBar: root.verticalBar
        barEdge: root.barEdge
        height: root.height

        onImplicitWidthChanged: root.scheduleLayout()
        onIndexChanged: root.scheduleLayout()
        onLauncherRequested: outputName => {
            root.launcherRequested(outputName);
        }
        onTimeSettingsRequested: root.timeSettingsRequested()
        selectedTrigger: root.selectedTrigger
        onPanelRequested: (trigger, kind) => root.panelRequested(trigger, kind)
    }
}
