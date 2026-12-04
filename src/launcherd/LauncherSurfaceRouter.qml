pragma ComponentBehavior: Bound

import QtQml

QtObject {
    id: root

    property var availableOutputNames: []
    property string focusedOutputName: ""
    property string targetOutputName: ""
    property string defaultSurfaceMode: "full-launcher"
    property string surfaceMode: "full-launcher"

    readonly property bool presented: targetOutputName.length > 0

    signal opened(string outputName)
    signal retargeted(string outputName)
    signal modeChanged(string surfaceMode)
    signal closed(string reason)

    function validSurfaceMode(mode) {
        return mode === "full-launcher" || mode === "search-bar";
    }

    function normalizedDefaultSurfaceMode() {
        return root.validSurfaceMode(root.defaultSurfaceMode)
            ? root.defaultSurfaceMode : "full-launcher";
    }

    function hasOutput(outputName) {
        if (typeof outputName !== "string" || outputName.length === 0)
            return false;
        const outputs = root.availableOutputNames || [];
        if (typeof outputs.length !== "number")
            return false;
        for (let index = 0; index < outputs.length; ++index) {
            if (outputs[index] === outputName)
                return true;
        }
        return false;
    }

    function resolvedOutputName(requestedOutputName) {
        if (root.hasOutput(requestedOutputName))
            return requestedOutputName;
        if (root.hasOutput(root.focusedOutputName))
            return root.focusedOutputName;
        const outputs = root.availableOutputNames || [];
        if (typeof outputs.length !== "number")
            return "";
        return outputs.length > 0 && typeof outputs[0] === "string"
            ? outputs[0] : "";
    }

    function requestOpenMode(requestedOutputName, requestedSurfaceMode) {
        const outputName = root.resolvedOutputName(requestedOutputName);
        if (outputName.length === 0
                || !root.validSurfaceMode(requestedSurfaceMode)) {
            return false;
        }
        if (root.targetOutputName === outputName
                && root.surfaceMode === requestedSurfaceMode) {
            return true;
        }

        const wasPresented = root.presented;
        const outputChanged = root.targetOutputName !== outputName;
        const priorMode = root.surfaceMode;
        root.targetOutputName = outputName;
        root.surfaceMode = requestedSurfaceMode;
        if (wasPresented && outputChanged)
            root.retargeted(outputName);
        else if (!wasPresented)
            root.opened(outputName);
        if (priorMode !== requestedSurfaceMode)
            root.modeChanged(requestedSurfaceMode);
        return true;
    }

    function requestOpen(requestedOutputName) {
        return root.requestOpenMode(
            requestedOutputName,
            root.normalizedDefaultSurfaceMode()
        );
    }

    function toggle(requestedOutputName) {
        return root.toggleMode(
            requestedOutputName,
            root.normalizedDefaultSurfaceMode()
        );
    }

    function toggleOutput(outputName) {
        return root.hasOutput(outputName)
            && !/[\u0000-\u001f\u007f]/.test(outputName)
            && root.toggle(outputName);
    }

    function toggleMode(requestedOutputName, requestedSurfaceMode) {
        const outputName = root.resolvedOutputName(requestedOutputName);
        if (outputName.length === 0
                || !root.validSurfaceMode(requestedSurfaceMode)) {
            return false;
        }
        if (root.targetOutputName === outputName
                && root.surfaceMode === requestedSurfaceMode) {
            root.dismiss("toggle");
            return true;
        }
        return root.requestOpenMode(outputName, requestedSurfaceMode);
    }

    function dismiss(reason) {
        if (!root.presented)
            return false;
        root.targetOutputName = "";
        root.surfaceMode = root.normalizedDefaultSurfaceMode();
        root.closed(typeof reason === "string" && reason.length > 0
            ? reason : "dismissed");
        return true;
    }

    function reconcileOutputs() {
        if (root.presented && !root.hasOutput(root.targetOutputName))
            root.dismiss("output-removed");
    }

    onAvailableOutputNamesChanged: root.reconcileOutputs()
}
