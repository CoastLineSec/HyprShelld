pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.Client
import HyprShelld.UI

Item {
    id: root

    required property var activation
    required property string outputName
    required property var workspaceSource
    property var media: null
    property var bluetooth: null
    property var keyboardSource: null
    property var systemMonitor: null
    property var captureMonitor: null
    property var network: null
    property bool verticalBar: false
    property string barEdge: verticalBar ? "left" : "top"
    property bool interactive: true
    property bool keyboardNavigationEnabled: false
    property bool animationsEnabled: true
    readonly property int stabilizationWindowMs: 2000

    signal launcherRequested(string outputName)
    signal timeSettingsRequested()
    signal panelRequested(Item trigger, int kind)
    property Item selectedTrigger

    readonly property bool digestValid: root.activation
        && /^[0-9a-f]{64}$/.test(
            String(root.activation.packageDigest || "")
        )
    readonly property bool planDigestValid: root.activation
        && /^[0-9a-f]{64}$/.test(
            String(root.activation.surfacePlanDigest || "")
        )
    readonly property int declarativePanel: root.activation?.runtimeKind === "declarative-area-v1"
        ? BarWidgetPopout.ApproximateLocation
        : root.activation?.runtimeKind === "declarative-converter-v1" ? BarWidgetPopout.UnitConverter : BarWidgetPopout.NoPanel
    readonly property bool declarativeSupported:
        root.activation
        && root.activation.compiledFallback === false
        && String(root.activation.componentType || "") === "bar-widget"
        && (root.declarativePanel !== BarWidgetPopout.NoPanel || root.activation.runtimeKind === "declarative-v1")
        && String(root.activation.factory || "").length === 0
        && root.digestValid
        && root.planDigestValid
        && typeof root.activation.declarativeText === "string"
        && root.activation.declarativeText.length > 0
        && root.activation.declarativeText.length <= 128
        && typeof root.activation.declarativeTooltip === "string"
        && root.activation.declarativeTooltip.length <= 256
        && typeof root.activation.declarativeMaximumWidth === "number"
        && Number.isInteger(root.activation.declarativeMaximumWidth)
        && root.activation.declarativeMaximumWidth >= 48
        && root.activation.declarativeMaximumWidth <= 512
        && root.hasExactKeys(root.activation.settings || ({}), [])
    readonly property bool builtinRequested: root.activation
        && String(root.activation.runtimeKind || "") === "builtin-v1"
    readonly property Item loadedComponent: componentLoader.item as Item

    function hasExactKeys(object, expectedKeys) {
        if (!object || typeof object !== "object" || Array.isArray(object))
            return false;
        const actual = Object.keys(object).sort();
        const expected = Array.from(expectedKeys).sort();
        if (actual.length !== expected.length)
            return false;
        for (let index = 0; index < expected.length; ++index) {
            if (actual[index] !== expected[index])
                return false;
        }
        return true;
    }

    function reportStable() {
        if (!root.declarativeSupported
                || componentLoader.status !== Loader.Ready)
            return;
        ComponentRuntimeClient.reportActivationStable(
            String(root.activation.instanceId),
            String(root.activation.componentId),
            String(root.activation.packageDigest),
            String(root.activation.surfacePlanDigest)
        );
    }

    function reportFailure(reason) {
        if (!root.declarativeSupported)
            return;
        ComponentRuntimeClient.reportActivationFailed(
            String(root.activation.instanceId),
            String(root.activation.componentId),
            String(root.activation.packageDigest),
            String(root.activation.surfacePlanDigest),
            reason
        );
    }

    objectName: root.builtinRequested
        ? "builtinComponentFactory-" + String(
            root.activation ? root.activation.instanceId : "invalid"
        )
        : "declarativeComponentFactory-" + String(
            root.activation ? root.activation.instanceId : "invalid"
        )
    implicitWidth: root.loadedComponent
        ? root.loadedComponent.implicitWidth
        : 0
    implicitHeight: root.loadedComponent
        ? root.loadedComponent.implicitHeight
        : 0

    Loader {
        id: componentLoader

        objectName: "trustedComponentLoader"
        anchors.fill: parent
        active: root.builtinRequested || root.declarativeSupported
        sourceComponent: root.builtinRequested
            ? builtinComponent
            : root.declarativeSupported
                ? declarativeComponent
                : null

        onLoaded: stabilizationTimer.restart()
        onStatusChanged: {
            if (status === Loader.Error)
                root.reportFailure("render-failed");
        }
    }

    Timer {
        id: stabilizationTimer

        objectName: "declarativeStabilizationTimer"
        interval: root.stabilizationWindowMs
        repeat: false
        onTriggered: root.reportStable()
    }

    Component {
        id: builtinComponent

        BuiltinComponentFactory {
            activation: root.activation
            verticalBar: root.verticalBar
            barEdge: root.barEdge
            outputName: root.outputName
            workspaceSource: root.workspaceSource
            media: root.media
            bluetooth: root.bluetooth
            keyboardSource: root.keyboardSource
            systemMonitor: root.systemMonitor
            captureMonitor: root.captureMonitor
            network: root.network
            interactive: root.interactive
            keyboardNavigationEnabled: root.keyboardNavigationEnabled
            animationsEnabled: root.animationsEnabled

            onLauncherRequested: outputName => {
                root.launcherRequested(outputName);
            }
            onTimeSettingsRequested: root.timeSettingsRequested()
            selectedTrigger: root.selectedTrigger
            onPanelRequested: (trigger, kind) => root.panelRequested(trigger, kind)
        }
    }

    Component {
        id: declarativeComponent

        DeclarativeComponentFactory {
            id: declarativePill
            selected: root.selectedTrigger === declarativePill
            animationsEnabled: root.animationsEnabled
            displayText: String(root.activation.declarativeText)
            tooltipText: String(root.activation.declarativeTooltip)
            maximumWidth: Number(root.activation.declarativeMaximumWidth)
            panelKind: root.declarativePanel
            instanceId: String(root.activation.instanceId)
            planDigest: String(root.activation.surfacePlanDigest)
            interactive: root.interactive
            keyboardNavigationEnabled: root.keyboardNavigationEnabled
            onPanelRequested: root.panelRequested(declarativePill, declarativePill.panelKind)
        }
    }
}
