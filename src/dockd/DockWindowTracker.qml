pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import HyprShelld.Dock
import "DockOverlap.js" as Overlap

Scope {
    id: root

    property var outputs: ({})
    property QtObject request: null
    property bool pending: false

    function refresh() {
        if (!Hyprland.requestSocketPath)
            return;
        if (request) {
            pending = true;
            return;
        }
        request = snapshot.createObject(root);
    }

    function finish(monitors, clients) {
        const previous = request;
        request = null;
        previous.destroy();
        if (monitors && clients)
            outputs = Overlap.project(monitors, clients);
        if (pending) {
            pending = false;
            coalesce.restart();
        }
    }

    // Hyprland reports workspace and map changes, but a floating window can
    // be moved or resized across the dock edge without a socket2 event.
    Timer {
        interval: Object.values(root.outputs).some(output => output.windows.length > 0) ? 400 : 2000
        running: true
        repeat: true
        onTriggered: root.refresh()
    }
    Timer {
        id: coalesce
        interval: 35
        onTriggered: root.refresh()
    }
    Connections {
        target: Hyprland
        function onRawEvent(event) {
            if (["openwindow", "closewindow", "movewindow", "movewindowv2", "workspace", "workspacev2",
                 "activespecial", "activespecialv2", "fullscreen", "changefloatingmode", "pin",
                 "monitoradded", "monitoraddedv2", "monitorremoved", "moveworkspace", "moveworkspacev2"].includes(event.name))
                coalesce.restart();
        }
    }
    Component {
        id: snapshot
        Scope {
            id: pair
            property var monitors: undefined
            property var clients: undefined
            function settle() {
                if (monitors !== undefined && clients !== undefined)
                    root.finish(monitors, clients);
            }
            HyprlandSocketRequest {
                socketPath: Hyprland.requestSocketPath
                command: "j/monitors"
                onSucceeded: payload => { pair.monitors = Overlap.decode(payload); pair.settle(); }
                onFailed: { pair.monitors = null; pair.settle(); }
            }
            HyprlandSocketRequest {
                socketPath: Hyprland.requestSocketPath
                command: "j/clients"
                onSucceeded: payload => { pair.clients = Overlap.decode(payload); pair.settle(); }
                onFailed: { pair.clients = null; pair.settle(); }
            }
        }
    }
    Component.onCompleted: Qt.callLater(root.refresh)
}
