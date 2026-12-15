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
    required property var selectors
    readonly property bool running: active && socketPath.length > 0
    readonly property bool switching: pending !== null
    property var observations: null
    property var pending: null
    property KeyboardLayoutButton requester: null
    property string failedSelector
    property string switchError: ""
    signal switched(Item button)
    property bool verifying: false
    property bool refreshQueued: false
    property HyprlandSocketRequest request: null
    property var compiledNames: new Map()

    function keyboardFor(selector: string): var {
        return observations?.find(item => item.selector === selector)?.keyboard ?? null;
    }

    function errorFor(selector: string): string {
        if (!observations)
            return qsTr("Keyboard status unavailable.");
        if (!keyboardFor(selector))
            return selector ? qsTr("Keyboard offline") : qsTr("No active keyboard reported by Hyprland.");
        return failedSelector === selector ? switchError : "";
    }

    function groupNames(device, cache) {
        if (device.rules && device.rules !== "evdev")
            return [];
        const fields = [device.layout, device.variant, device.model, device.options];
        if (fields.some(value => value !== undefined && (typeof value !== "string" || value.length > 4096)))
            return [];
        const signature = JSON.stringify(fields);
        if (!cache.has(signature))
            cache.set(signature, compiledNames.get(signature) ?? KeyboardLayoutCatalog.inspect(
                device.layout, device.variant || "", device.model || "", device.options || "").names);
        return cache.get(signature);
    }

    // A layout event can arrive after a device snapshot was taken but
    // before its reply arrives. Coalesce that burst into a fresh read.
    function layoutChanged() {
        if (request)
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

    function select(index: int, button: KeyboardLayoutButton) {
        if (!running || switching || !button?.enabled)
            return;
        const selector = button.selector;
        const shown = observations?.find(item => item.selector === selector);
        if (!selectors.includes(selector)
                || !Protocol.switchRequest(shown, shown, index, KeyboardLayoutWidgetSettings.validKeyboard))
            return;
        switchError = "";
        requester = button;
        pending = { shown, index };
        // A poll already in flight may predate the click.
        layoutChanged();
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
        if (refreshQueued && payload !== null) {
            refresh();
            return;
        }

        // Retain compiled keymaps only for the current visible targets.
        const cache = new Map();
        const next = payload === null ? null : Protocol.snapshots(payload, selectors,
            device => groupNames(device, cache));
        compiledNames = cache;
        const button = requester && requester.selector === pending.shown.selector ? requester : null;
        let confirmed = false;
        if (pending) {
            const { shown, index } = pending;
            const current = next?.find(item => item.selector === shown.selector);
            if (!verifying && button?.enabled) {
                const change = Protocol.switchRequest(shown, current, index, KeyboardLayoutWidgetSettings.validKeyboard);
                if (change) {
                    send(change);
                    return;
                }
            }
            confirmed = verifying && Protocol.sameKeymap(shown, current) && current.keyboard.index === index;
            if (!confirmed && button && current) {
                failedSelector = shown.selector;
                switchError = qsTr("Could not switch keyboard layout. Check the keyboard and try again.");
                clearError.restart();
            }
            pending = null;
            requester = null;
            verifying = false;
        }
        // Avoid rebuilding the panel (and losing keyboard focus) on lock polls.
        if (JSON.stringify(next) !== JSON.stringify(observations))
            observations = next;
        if (confirmed && button)
            switched(button);
        if (refreshQueued)
            Qt.callLater(refresh);
    }

    function reset() {
        if (request) {
            request.cancel();
            request.destroy();
            request = null;
        }
        pending = null;
        requester = null;
        verifying = false;
        refreshQueued = false;
        switchError = "";
        observations = null;
        compiledNames = new Map();
        Qt.callLater(refresh);
    }

    onSelectorsChanged: Qt.callLater(layoutChanged)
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
