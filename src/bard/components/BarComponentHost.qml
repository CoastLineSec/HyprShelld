pragma ComponentBehavior: Bound

import QtQuick
import Quickshell

Item {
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
    implicitWidth: componentLayout.implicitWidth
    implicitHeight: componentLayout.implicitHeight
    clip: true

    ScriptModel {
        id: instanceModel

        values: Array.from(root.instances || [])
        objectProp: "instanceId"
        comparisonMode: ObjectComparison.Identity
    }

    Item {
        id: componentLayout

        readonly property int spacing: 8
        width: root.width
        height: root.height
        implicitHeight: root.height

        // ScriptModel can move a delegate without changing its stacking order.
        // Place widgets in their model order once the repeater finishes updating.
        function updateLayout() {
            let offset = 0;
            let hasPrevious = false;
            for (let i = 0; i < componentRepeater.count; ++i) {
                const widget = componentRepeater.itemAt(i);
                if (!widget)
                    continue;
                if (widget.width > 0 && hasPrevious)
                    offset += spacing;
                widget.x = offset;
                if (widget.width > 0) {
                    offset += widget.width;
                    hasPrevious = true;
                }
            }
            implicitWidth = offset;
        }

        Repeater {
            id: componentRepeater

            model: instanceModel

            onCountChanged: Qt.callLater(componentLayout.updateLayout)

            delegate: ComponentFactory {
                required property int index
                required property var modelData

                activation: modelData
                outputName: root.outputName
                workspaceSource: root.workspaceSource
                interactive: root.interactive
                keyboardNavigationEnabled:
                    root.keyboardNavigationEnabled
                animationsEnabled: root.animationsEnabled
                width: implicitWidth
                height: componentLayout.height

                onWidthChanged: Qt.callLater(componentLayout.updateLayout)
                onIndexChanged: Qt.callLater(componentLayout.updateLayout)
                onLauncherRequested: outputName => {
                    root.launcherRequested(outputName);
                }
                onTimeSettingsRequested: root.timeSettingsRequested()
                selectedTrigger: root.selectedTrigger
                onNotificationsRequested: trigger => root.notificationsRequested(trigger)
            }
        }
    }
}
