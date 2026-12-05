pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import "HyprlandWorkspaceProtocol.js" as Protocol

Scope {
    id: root

    required property bool enabled
    required property string socketPath
    property list<string> outputs: []
    property HyprlandSocketRequest activeRequest: null
    property bool refreshPending: false

    function refresh() {
        if (!root.enabled || !root.socketPath)
            return;
        root.refreshPending = true;
        if (!root.activeRequest) {
            retry.stop();
            Qt.callLater(root.readLayers);
        }
    }

    function readLayers() {
        if (!root.enabled || !root.refreshPending || root.activeRequest)
            return;
        root.refreshPending = false;
        root.activeRequest = request.createObject(root) as HyprlandSocketRequest;
    }

    function finish(result) {
        const finished = root.activeRequest;
        root.activeRequest = null;
        finished.destroy();
        if (root.refreshPending) {
            // A map/unmap or hotplug during this snapshot supersedes it.
            Qt.callLater(root.readLayers);
        } else if (result === null) {
            root.outputs = [];
            retry.restart();
        } else {
            root.outputs = result;
        }
    }

    Timer {
        id: retry
        interval: 1000
        onTriggered: root.refresh()
    }

    Component {
        id: request
        HyprlandSocketRequest {
            socketPath: root.socketPath
            command: "j/layers"
            onSucceeded: payload => root.finish(Protocol.dockOutputs(payload))
            onFailed: root.finish(null)
        }
    }

    onSocketPathChanged: root.refresh()
    Component.onCompleted: root.refresh()
}
