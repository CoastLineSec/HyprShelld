pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import HyprShelld.UI
import "KeyboardLayoutProtocol.js" as Protocol

Scope {
    id: root

    required property string socketPath
    required property bool active
    required property bool monitorLocks
    readonly property bool running: active && socketPath.length > 0
    readonly property bool switching: target >= 0
    property var keyboard: null
    property string switchError: ""
    readonly property string error: switchError || (!keyboard ? qsTr("No active keyboard reported by Hyprland.") : "")
    signal switched()
    property int target: -1
    property bool verifying: false
    property bool refreshQueued: false
    property HyprlandSocketRequest request: null

    property string mapSignature: ""
    property var compiledNames: []

    function groupNames(device) {
        if (device.rules && device.rules !== "evdev")
            return [];
        const fields = [device.layout, device.variant, device.model, device.options];
        if (fields.some(value => value !== undefined && (typeof value !== "string" || value.length > 4096)))
            return [];
        const signature = JSON.stringify(fields);
        if (mapSignature !== signature) {
            compiledNames = KeyboardLayoutCatalog.inspect(device.layout, device.variant || "",
                device.model || "", device.options || "").names;
            mapSignature = signature;
        }
        return compiledNames;
    }

    // A layout event can arrive after a device snapshot was taken but
    // before its reply arrives. Coalesce that burst into a fresh read.
    function layoutChanged() {
        if (request && !switching)
            refreshQueued = true;
        else
            refresh();
    }

    function refresh() {
        if (!running || request)
            return;
        refreshQueued = false;
        send("j/devices");
    }

    function select(index: int) {
        if (!running || switching || !Protocol.switchRequest(keyboard, keyboard, index))
            return;
        switchError = "";
        target = index;
        // Revalidate the displayed set before applying an index. A pending
        // read can be used for this check as well.
        refresh();
    }

    function send(command: string) {
        request = requestComponent.createObject(root, { socketPath: socketPath, command: command });
        if (!request)
            finish(null);
    }

    function finish(payload: var) {
        const command = request?.command;
        request?.destroy();
        request = null;
        if (command !== "j/devices" && payload !== null) {
            verifying = true;
            refresh();
            return;
        }
        const next = payload === null ? null : Protocol.snapshot(payload, groupNames);
        const attempted = switching;
        if (attempted) {
            if (!verifying) {
                const change = Protocol.switchRequest(keyboard, next, target);
                if (change) {
                    send(change);
                    return;
                }
            }
            if (!verifying || !next || next.index !== target || next.device !== keyboard.device
                    || JSON.stringify(next.layouts) !== JSON.stringify(keyboard.layouts)) {
                switchError = qsTr("Could not switch keyboard layout. Check the active keyboard and try again.");
                clearError.restart();
            }
            target = -1;
            verifying = false;
        }
        // Avoid rebuilding the panel (and losing keyboard focus) on lock polls.
        if (JSON.stringify(next) !== JSON.stringify(keyboard))
            keyboard = next;
        if (attempted && !switchError)
            switched();
        if (refreshQueued)
            Qt.callLater(refresh);
    }

    function reset() {
        if (request) {
            request.cancel();
            request.destroy();
            request = null;
        }
        target = -1;
        verifying = false;
        refreshQueued = false;
        switchError = "";
        keyboard = null;
        mapSignature = "";
        compiledNames = [];
        Qt.callLater(refresh);
    }

    onActiveChanged: reset()
    onSocketPathChanged: reset()
    onMonitorLocksChanged: if (monitorLocks) Qt.callLater(refresh)
    Component.onCompleted: Qt.callLater(refresh)

    Timer {
        id: clearError
        interval: 5000
        onTriggered: root.switchError = ""
    }

    // Hyprland sends layout events but no lock LED events. Also catch device
    // replacement and missed events without running one poller per output.
    Timer {
        running: root.running
        interval: root.monitorLocks ? 500 : 5000
        repeat: true
        onTriggered: root.refresh()
    }

    Component {
        id: requestComponent
        HyprlandSocketRequest {
            isComplete: Protocol.completeResponse
            onSucceeded: payload => root.finish(payload)
            onFailed: root.finish(null)
        }
    }
}
