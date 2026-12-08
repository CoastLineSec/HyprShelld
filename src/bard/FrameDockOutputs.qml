pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import "HyprlandWorkspaceProtocol.js" as Protocol

Scope {
    id: root

    required property string socketPath
    property var layers: ({})
    readonly property list<string> outputs: Protocol.dockOutputs(layers)

    function bounds(screen: ShellScreen, namespaceName: string): rect {
        const layer = layers[screen?.name]?.[namespaceName];
        if (!layer || !Number.isFinite(layer.x) || !Number.isFinite(layer.y)
                || !(layer.w > 0) || !(layer.h > 0))
            return Qt.rect(0, 0, 0, 0);
        return Qt.rect(layer.x - screen.x, layer.y - screen.y, layer.w, layer.h);
    }
    property HyprlandSocketRequest activeRequest: null
    property bool refreshPending: false

    function refreshAfterLayerEvent(closing: bool) {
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
            root.layers = ({});
            retry.restart();
        } else {
            root.layers = result;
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
            onSucceeded: payload => root.finish(Protocol.panelLayers(payload))
            onFailed: root.finish(null)
        }
    }

    onSocketPathChanged: root.refresh()
    Component.onCompleted: root.refreshAfterLayerEvent(true)
}
