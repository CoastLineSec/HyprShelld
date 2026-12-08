pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import "HyprlandWorkspaceProtocol.js" as Protocol

Scope {
    id: root

    required property string socketPath
    property list<string> outputs: []
    property HyprlandSocketRequest activeRequest: null
    property bool refreshPending: false

    function layersChanged(closing: bool) {
        root.refresh();
        if (closing) {
            // closelayer can precede removal from j/layers. Check again over
            // several compositor frames, coalescing any burst of close events.
            settle.interval = 80;
            settle.restart();
        }
    }

    function refresh() {
        if (!root.socketPath)
            return;
        root.refreshPending = true;
        if (!root.activeRequest) {
            retry.stop();
            Qt.callLater(root.readLayers);
        }
    }

    function readLayers() {
        if (!root.socketPath || !root.refreshPending || root.activeRequest)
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

    Timer {
        id: settle
        onTriggered: {
            root.refresh();
            if (interval < 1280 && root.outputs.length > 0) {
                interval *= 4;
                restart();
            }
        }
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
    Component.onCompleted: root.layersChanged(true)
}
