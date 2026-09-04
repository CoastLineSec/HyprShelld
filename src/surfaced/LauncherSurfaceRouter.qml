pragma ComponentBehavior: Bound

import QtQml

QtObject {
    id: root

    property var availableOutputNames: []
    property string focusedOutputName: ""
    property string targetOutputName: ""

    readonly property bool presented: targetOutputName.length > 0

    signal opened(string outputName)
    signal retargeted(string outputName)
    signal closed(string reason)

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

    function requestOpen(requestedOutputName) {
        const outputName = root.resolvedOutputName(requestedOutputName);
        if (outputName.length === 0)
            return false;
        if (root.targetOutputName === outputName)
            return true;

        const wasPresented = root.presented;
        root.targetOutputName = outputName;
        if (wasPresented)
            root.retargeted(outputName);
        else
            root.opened(outputName);
        return true;
    }

    function toggle(requestedOutputName) {
        const outputName = root.resolvedOutputName(requestedOutputName);
        if (outputName.length === 0)
            return false;
        if (root.targetOutputName === outputName) {
            root.dismiss("toggle");
            return true;
        }
        return root.requestOpen(outputName);
    }

    function dismiss(reason) {
        if (!root.presented)
            return false;
        root.targetOutputName = "";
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
