pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import HyprShelld.Dock
import "PanelOverlap.js" as Overlap

Scope {
    id: root

    property var outputs: ({})
    property QtObject request: null
    property bool pending: false
    property int eventGeneration: 0

    function barOverlaps(name: string, edge: string, thickness: real, margin: real,
                         width: real, height: real): bool {
        return Overlap.barOverlaps(outputs, name, edge, thickness, margin, width, height);
    }

    function dockOverlaps(name: string, edge: string, thickness: real, width: real, height: real): bool {
        return Overlap.overlaps(outputs[name], edge, thickness, width, height);
    }

    function refresh() {
        if (!Hyprland.requestSocketPath) {
            outputs = ({});
            return;
        }
        if (request) {
            pending = true;
            return;
        }
        request = snapshot.createObject(root, { generation: eventGeneration });
    }

    function finish(generation, monitors, clients) {
        const previous = request;
        request = null;
        previous.destroy();
        // A workspace or map change between replies invalidates the pair.
        // Leave the panels visible until we can establish a fresh overlap.
        outputs = generation === eventGeneration && monitors && clients
            ? Overlap.project(monitors, clients) : ({});
        if (pending) {
            pending = false;
            coalesce.restart();
        }
    }

    // Hyprland reports workspace and map changes, but a floating window can
    // be moved or resized across a panel edge without a socket2 event.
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
                 "monitoradded", "monitoraddedv2", "monitorremoved", "monitorremovedv2", "moveworkspace",
                 "moveworkspacev2", "configreloaded"].includes(event.name)) {
                ++root.eventGeneration;
                coalesce.restart();
            }
        }
    }
    Component {
        id: snapshot
        Scope {
            id: pair
            required property int generation
            property var monitors: undefined
            property var clients: undefined
            function settle() {
                if (monitors !== undefined && clients !== undefined)
                    root.finish(generation, monitors, clients);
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
