//@ pragma ShellId hyprshelld-hyprland-source-test
//@ pragma StateDir $BASE/hyprshelld/hyprland-source-test
//@ pragma CacheDir $BASE/hyprshelld/hyprland-source-test
//@ pragma DataDir $BASE/hyprshelld/hyprland-source-test

pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI
import Quickshell
import Quickshell.Io
import "bard"
import "bard/HyprlandWorkspaceProtocol.js" as WorkspaceProtocol
import "bard/WorkspaceProjection.js" as Projection

ShellRoot {
    id: root

    readonly property string runtimeRoot: Quickshell.env("XDG_RUNTIME_DIR")
    readonly property string requestPath: runtimeRoot + "/hyprshelld-request.sock"
    readonly property string eventPath: runtimeRoot + "/hyprshelld-event.sock"

    property var captures: []
    property int phase: 0
    property int activeGroup: 0
    property bool customKeymap: false
    property bool capsLock: false
    property string keyboardName: "test-keyboard"
    property int switchCount: 0
    property bool externalConnected: true
    property int externalGroup: 0
    property string externalAddress: "a"
    property int externalSwitches: 0
    readonly property KeyboardLayoutButton primary: KeyboardLayoutButton {
        keyboard: keyboardSource.keyboardFor(selector)
        error: keyboardSource.errorFor(selector)
    }
    readonly property KeyboardLayoutButton external: KeyboardLayoutButton {
        displaySettings: ({keyboard: "external", display: "code", showNumLock: true, showCapsLock: true})
        keyboard: keyboardSource.keyboardFor(selector)
        error: keyboardSource.errorFor(selector)
    }
    property int confirmed: 0
    property bool failed: false
    property bool hungRequest: false
    property bool injectedCycleEvent: false
    property bool legacyStatus: false
    property string editorTitle: "Editor"
    property bool staleActionChecked: false
    property var eventClient: null
    property var commandsReceived: []
    property var commandsCompleted: []
    property var dispatches: []
    property var retainedSnapshot: null
    property int retainedRevision: 0

    function check(condition, message) {
        if (condition)
            return true;
        root.failed = true;
        console.error("HYPRLAND_SOURCE_FAIL: " + message);
        Qt.quit();
        return false;
    }

    function statusResponse() {
        return root.legacyStatus
            ? "unknown request\n"
            : '{"configProvider":"lua"}';
    }

    function workspaceResponse() {
        return JSON.stringify([
            {
                id: 1,
                name: "1",
                monitor: "DP-4",
                monitorID: 0,
                windows: 1,
                hasfullscreen: true,
                ispersistent: false,
                lastwindow: "0xa"
            },
            {
                id: -44,
                name: "écriture",
                monitor: "DP-4",
                monitorID: 0,
                windows: 1,
                hasfullscreen: false,
                ispersistent: true,
                lastwindow: "0xb"
            }
        ]);
    }

    function monitorResponse() {
        return JSON.stringify([{
            id: 0,
            name: "DP-4",
            focused: true,
            activeWorkspace: {
                id: 1,
                name: "1"
            },
            specialWorkspace: {
                id: 0,
                name: ""
            }
        }]);
    }

    function clientResponse() {
        return JSON.stringify([
            {
                address: "a",
                stableId: "18000001",
                workspace: { id: 1, name: "1" },
                monitor: 0,
                mapped: true,
                hidden: false,
                visible: true,
                floating: false,
                fullscreen: 1,
                fullscreenHandler: "default",
                class: "org.example.Editor",
                initialClass: "org.example.Editor",
                title: root.editorTitle,
                focusHistoryID: 0
            },
            {
                address: "b",
                workspace: { id: -44, name: "écriture" },
                monitor: 0,
                mapped: true,
                hidden: false,
                visible: true,
                floating: false,
                fullscreen: 0,
                fullscreenHandler: "default",
                class: "org.example.Browser",
                initialClass: "org.example.Browser",
                title: "Browser",
                focusHistoryID: 1
            }
        ]);
    }

    function responseFor(command) {
        if (command === "j/devices") {
            const keyboards = [{name: keyboardName, main: true, active_layout_index: activeGroup,
                layout: "us,de", variant: ",", capsLock: capsLock, numLock: true,
                active_keymap: customKeymap ? "Italian" : activeGroup ? "German" : "English (US)"}];
            if (externalConnected)
                keyboards.push({name: "external", main: false, address: externalAddress,
                    active_layout_index: externalGroup, layout: "fr,de", variant: ",",
                    active_keymap: externalGroup ? "German" : "French", capsLock: false, numLock: true});
            return JSON.stringify({keyboards});
        }
        if (command === "/switchxkblayout external 1") {
            ++externalSwitches;
            externalGroup = 1;
            return "ok";
        }
        if (command === "/switchxkblayout main 1") {
            ++switchCount;
            if (switchCount === 1)
                activeGroup = 1;
            return "ok";
        }
        if (command === "j/status")
            return root.statusResponse();
        if (command === "j/workspaces")
            return root.workspaceResponse();
        if (command === "j/monitors")
            return root.monitorResponse();
        if (command === "j/clients")
            return root.clientResponse();
        return "";
    }

    function handleRequest(connection, command) {
        root.commandsReceived = root.commandsReceived.concat([command]);
        if (!root.hungRequest && command === "j/status") {
            root.hungRequest = true;
            return;
        }

        const response = root.responseFor(command);
        if (!root.check(response.length > 0, "unexpected request " + command))
            return;
        root.commandsCompleted = root.commandsCompleted.concat([command]);

        if (!root.injectedCycleEvent && command === "j/workspaces") {
            root.injectedCycleEvent = true;
            root.emitEvent("openwindow>>c,-44,org.example.Terminal,Terminal");
            for (let index = 0; index < 40; ++index) {
                root.emitEvent(
                    "windowtitlev2>>a,Editor " + String(index)
                );
            }
        }
        connection.respondInChunks(response);
    }

    function emitEvent(line) {
        if (!root.eventClient || !root.eventClient.connected)
            return false;
        root.eventClient.write(String(line) + "\n");
        root.eventClient.flush();
        return true;
    }

    function sequenceMatches(offset) {
        const expected = [
            "j/status",
            "j/workspaces",
            "j/monitors",
            "j/clients"
        ];
        if (root.commandsCompleted.length < offset + expected.length)
            return false;
        for (let index = 0; index < expected.length; ++index) {
            if (root.commandsCompleted[offset + index] !== expected[index])
                return false;
        }
        return true;
    }

    function validateLuaActions() {
        if (!root.check(source.usingLua, "Lua status was not published"))
            return false;
        if (!root.check(source.configProvider === "lua",
                "Lua provider was not published")) {
            return false;
        }
        if (!root.check(source.snapshot.workspaces[1].name === "écriture"
                && source.snapshot.workspaces[1].persistent,
                "real named/persistent workspace fields were not normalized")) {
            return false;
        }
        if (!root.check(source.coveringModeForOutput("DP-4") === 1,
                "maximized covering mode was not projected per output")) {
            return false;
        }
        if (!root.check(source.coveringModeForOutput("DP-9") === 0,
                "unknown output did not fail safe to floating mode")) {
            return false;
        }
        if (!root.check(source.activateWorkspace("DP-4", -44),
                "valid Lua workspace action was rejected")) {
            return false;
        }
        if (!root.check(source.activateWindow("DP-4", 1, "0xa"),
                "valid Lua window action was rejected")) {
            return false;
        }
        if (!root.check(!source.activateWorkspace("DP-9", -44),
                "cross-output workspace action was accepted")) {
            return false;
        }
        if (!root.check(!source.activateWindow("DP-4", -44, "0xb"),
                "inactive-workspace window action was accepted")) {
            return false;
        }
        return root.check(
            JSON.stringify(root.dispatches) === JSON.stringify([
                'hl.dsp.focus({ workspace = "name:écriture" })',
                'hl.dsp.focus({ window = "address:0xa" })'
            ]),
            "Lua dispatch commands were not exact"
        );
    }

    function validateLegacyActions() {
        if (!root.check(!source.usingLua,
                "legacy status did not replace Lua status")) {
            return false;
        }
        if (!root.check(source.configProvider === "legacy",
                "legacy provider was not published")) {
            return false;
        }
        if (!root.check(source.activateWorkspace("DP-4", -44),
                "valid legacy workspace action was rejected")) {
            return false;
        }
        if (!root.check(source.activateWindow("DP-4", 1, "a"),
                "valid legacy window action was rejected")) {
            return false;
        }
        const count = root.dispatches.length;
        return root.check(
            root.dispatches[count - 2] === "workspace name:écriture"
                && root.dispatches[count - 1]
                    === "focuswindow address:0xa",
            "legacy dispatch commands were not exact"
        );
    }

    function advance() {
        if (root.failed)
            return;

        if (root.phase === 0
                && source.actionsAvailable
                && source.snapshot.revision >= 1) {
            if (!root.check(root.hungRequest,
                    "request timeout fixture was not exercised")) {
                return;
            }
            if (!root.check(root.commandsReceived[0] === "j/status"
                    && root.commandsReceived[1] === "j/status",
                    "timed-out request was not recreated")) {
                return;
            }
            if (!root.check(root.commandsCompleted.length === 6
                    && root.commandsCompleted[0] === "j/status"
                    && root.commandsCompleted[1] === "j/workspaces"
                    && root.sequenceMatches(2),
                    "event-invalidated query cycle was not discarded and restarted atomically")) {
                return;
            }
            for (const line of ["screencast>>1,monitor", "screencastv2>>1,monitor,Virtual-1",
                    "screencast>>1,window", "screencastv2>>1,window,Private title, commas",
                    "screencast>>1,region", "screencast>>1,workspace", "screencast>>0,window",
                    "screencast>>0,window,extra", "screencast>>2,monitor", "screencast>>1,other"])
                source._handleEventLine(line);
            if (!root.check(root.captures.join(",") === "+monitor,+window,+region,+workspace,-window",
                    "capture events must strip targets and ignore duplicate or malformed events"))
                return;
            if (!root.validateLuaActions())
                return;
            root.legacyStatus = true;
            if (!root.check(root.emitEvent("configreloaded>>"),
                    "could not emit legacy refresh event")) {
                return;
            }
            root.phase = 1;
            return;
        }

        if (root.phase === 1
                && source.actionsAvailable
                && source.snapshot.revision >= 2
                && source.configProvider === "legacy") {
            if (!root.check(root.sequenceMatches(6),
                    "legacy refresh query cycle was out of order")) {
                return;
            }
            if (!root.validateLegacyActions())
                return;
            if (!root.check(root.emitEvent("movewindowv2>>a,-44,écriture"),
                    "could not emit stale-action event")) {
                return;
            }
            root.phase = 2;
            return;
        }

        if (root.phase === 2) {
            if (!root.staleActionChecked && !source.actionsAvailable) {
                const dispatchCount = root.dispatches.length;
                const target = Projection.activeWindow(source.snapshot, "DP-4", "monitor", false).target;
                if (!root.check(!source.activateWorkspace("DP-4", -44)
                        && !source.performWindowAction("DP-4", "monitor", target, "close", null)
                        && root.dispatches.length === dispatchCount,
                        "stale action was dispatched")) {
                    return;
                }
                root.staleActionChecked = true;
            }
            if (root.staleActionChecked
                    && source.actionsAvailable
                    && source.snapshot.revision >= 3) {
                root.retainedSnapshot = source.snapshot;
                root.retainedRevision = source.snapshot.revision;
                eventServer.active = false;
                if (root.eventClient)
                    root.eventClient.connected = false;
                root.phase = 3;
            }
            return;
        }

        if (root.phase === 3 && !source.available) {
            if (!root.check(!source.actionsAvailable,
                    "actions remained available through event loss")) {
                return;
            }
            if (!root.check(source.snapshot === root.retainedSnapshot
                    && source.snapshot.revision === root.retainedRevision,
                    "last-known-good snapshot was discarded")) {
                return;
            }
            eventServer.active = true;
            root.phase = 4;
            return;
        }

        if (root.phase === 4
                && source.actionsAvailable
                && source.snapshot.revision > root.retainedRevision) {
            if (!root.check(source.available && source.live,
                    "source did not recover after event server returned")) {
                return;
            }
            if (!root.check(root.sequenceMatches(14),
                    "reconnect query cycle was out of order")) {
                return;
            }
            source.trackWindowTitles = true;
            root.retainedRevision = source.snapshot.revision;
            root.phase = 5;
            return;
        }
        if (root.phase === 5 && source.actionsAvailable && source.snapshot.revision > root.retainedRevision) {
            root.editorTitle = "Updated document";
            root.retainedRevision = source.snapshot.revision;
            for (let i = 0; i < 40; ++i)
                root.emitEvent("windowtitlev2>>a,stale event text");
            root.emitEvent("windowtitle>>a");
            root.phase = 6;
            return;
        }
        if (root.phase === 6 && source.actionsAvailable && source.snapshot.revision > root.retainedRevision) {
            if (!root.check(source.snapshot.clients[0].title === root.editorTitle
                    && source.snapshot.revision === root.retainedRevision + 1,
                    "title events did not refresh from the authoritative client snapshot"))
                return;
            const target = Projection.activeWindow(source.snapshot, "DP-4", "monitor", false).target;
            const action = (captured, verb, ws) => source.performWindowAction("DP-4", "monitor", captured, verb, ws);
            const replaced = Object.assign({}, target, {stableId: "18000002"});
            const count = root.dispatches.length;
            if (!root.check(!action(replaced, "close", null)
                    && !action(target, "move", {id: 9})
                    && !action(target, "maximize", null)
                    && root.dispatches.length === count, "stale or invalid window command was accepted"))
                return;
            if (!root.check(action(target, "close", null) && root.dispatches.length === count + 1
                    && root.dispatches[count] === WorkspaceProtocol.windowActionDispatch(source.usingLua, target, "close", null),
                    "window action was not sent to the captured client"))
                return;
            root.phase = 7;
            return;
        }
        if (root.phase === 7 && primary.keyboard) {
            if (!root.check(primary.keyboard.code === "US" && root.switchCount === 0, "initial layout"))
                return;
            keyboardSource.select(1, primary);
            keyboardSource.select(1, primary);
            root.phase = 8;
            return;
        }
        if (root.phase === 8 && !keyboardSource.switching) {
            if (!root.check(primary.keyboard?.code === "DE" && root.switchCount === 1
                    && root.confirmed === 1, "switching must read back the selected layout once"))
                return;
            root.activeGroup = 0;
            root.emitEvent("activelayout>>test-keyboard,stale");
            root.phase = 9;
            return;
        }
        if (root.phase === 9 && primary.keyboard?.code === "US") {
            root.keyboardName = "replacement";
            keyboardSource.select(1, primary);
            root.phase = 10;
            return;
        }
        if (root.phase === 10 && !keyboardSource.switching) {
            if (!root.check(root.switchCount === 1 && primary.error.length > 0
                    && primary.keyboard?.device === "replacement", "stale keyboard accepted"))
                return;
            keyboardSource.select(1, primary);
            root.phase = 11;
            return;
        }
        if (root.phase === 11 && !keyboardSource.switching) {
            if (!root.check(root.switchCount === 2 && primary.error.length > 0
                    && root.confirmed === 1 && primary.keyboard?.code === "US",
                    "unconfirmed switch reported as successful"))
                return;
            root.phase = 12;
            return;
        }
        if (root.phase === 12) {
            root.capsLock = true;
            root.phase = 13;
            return;
        }
        if (root.phase === 13 && primary.keyboard?.capsLock) {
            root.customKeymap = true;
            root.emitEvent("configreloaded>>");
            root.phase = 14;
            return;
        }
        if (root.phase === 14 && primary.keyboard?.name === "Italian") {
            keyboardSource.select(1, primary);
            if (!root.check(primary.keyboard.layouts.length === 0 && primary.keyboard.code === ""
                    && !keyboardSource.switching && root.switchCount === 2, "custom keymap treated as saved layouts"))
                return;
            root.customKeymap = false;
            root.emitEvent("configreloaded>>");
            root.phase = 15;
            return;
        }
        if (root.phase === 15 && primary.keyboard?.code === "US") {
            if (!root.check(root.switchCount === 2, "custom keymap dispatched a switch"))
                return;
            if (!root.check(external.keyboard?.code === "FR" && external.showNum && !external.showCaps
                    && primary.keyboard.capsLock, "external keyboard inherited main state"))
                return;
            // A same-name replacement between display and preflight is stale.
            root.externalAddress = "b";
            keyboardSource.select(1, external);
            root.phase = 16;
            return;
        }
        if (root.phase === 16 && !keyboardSource.switching) {
            if (!root.check(!root.externalSwitches && external.error.length && !primary.error,
                    "stale external keyboard or unscoped error"))
                return;
            keyboardSource.select(1, external);
            root.phase = 17;
            return;
        }
        if (root.phase === 17 && !keyboardSource.switching) {
            if (!root.check(root.externalSwitches === 1 && external.keyboard?.code === "DE"
                    && primary.keyboard?.code === "US" && root.confirmed === 2 && !external.error,
                    "external switch was not verified independently"))
                return;
            root.externalConnected = false;
            keyboardSource.select(0, external);
            root.phase = 18;
            return;
        }
        if (root.phase === 18 && !keyboardSource.switching) {
            keyboardSource.select(1, external);
            if (!root.check(!external.keyboard && !external.showNum && !external.showCaps && external.error.length
                    && !keyboardSource.switching && root.switchCount === 2 && !primary.error,
                    "unplugged target fell back to the main keyboard"))
                return;
            root.externalConnected = true;
            root.externalAddress = "c";
            root.externalGroup = 0;
            root.phase = 19;
            return;
        }
        if (root.phase === 19 && external.keyboard?.code === "FR") {
            if (!root.check(external.showNum && !external.error && root.externalSwitches === 1,
                    "reconnected target retained stale error or retried a switch"))
                return;
            keyboardSource.refresh();
            root.phase = 20;
            return;
        }
        if (root.phase === 20) {
            if (!root.check(!primary.keyboard && !external.keyboard && !keyboardSource.request
                    && !keyboardSource.switching, "keyboard state retained after deactivation"))
                return;
            keyboardSource.select(1, primary);
            if (!root.check(!keyboardSource.request, "inactive source started a request"))
                return;
            console.info("HYPRLAND_SOURCE_PASS");
            Qt.quit();
        }
    }

    KeyboardLayoutSource {
        id: keyboardSource
        socketPath: root.requestPath
        active: root.phase >= 7 && root.phase < 20
        selectors: ["", "external"]
        monitorLocks: root.phase >= 12
        onSwitched: button => {
            if (root.check(button === (root.confirmed ? root.external : root.primary), "wrong widget confirmed"))
                ++root.confirmed;
        }
    }

    HyprlandWorkspaceSource {
        id: source

        requestSocketPath: root.requestPath
        eventSocketPath: root.eventPath
        onKeyboardChanged: keyboardSource.layoutChanged()
        onCaptureChanged: (started, kind) => root.captures.push((started ? "+" : "-") + kind)
        onDispatchRequested: command => {
            root.dispatches = root.dispatches.concat([command]);
        }
    }

    SocketServer {
        id: requestServer

        path: root.requestPath
        active: false

        handler: Socket {
            id: requestConnection

            property bool handled: false
            property string pendingTail: ""

            function respondInChunks(response) {
                const text = String(response);
                const split = Math.max(1, Math.floor(text.length / 2));
                requestConnection.pendingTail = text.slice(split);
                requestConnection.write(text.slice(0, split));
                requestConnection.flush();
                requestConnection.responseTailTimer.restart();
            }

            parser: StdioCollector {
                waitForEnd: false
                onDataChanged: {
                    const command = text.trim();
                    if (!requestConnection.handled && command.length > 0) {
                        requestConnection.handled = true;
                        root.handleRequest(requestConnection, command);
                    }
                }
            }

            property Timer responseTailTimer: Timer {
                id: responseTailTimer

                interval: 15
                repeat: false
                onTriggered: {
                    requestConnection.write(requestConnection.pendingTail);
                    requestConnection.flush();
                    requestConnection.pendingTail = "";
                }
            }
        }
    }

    SocketServer {
        id: eventServer

        path: root.eventPath
        active: false

        handler: Socket {
            id: acceptedEventClient

            Component.onCompleted: root.eventClient = acceptedEventClient

            onConnectionStateChanged: {
                if (!connected && root.eventClient === acceptedEventClient)
                    root.eventClient = null;
            }
        }
    }

    Timer {
        interval: 175
        running: true
        repeat: false
        onTriggered: eventServer.active = true
    }

    Timer {
        interval: 550
        running: true
        repeat: false
        onTriggered: requestServer.active = true
    }

    Timer {
        interval: 20
        running: true
        repeat: true
        onTriggered: root.advance()
    }

    Timer {
        interval: 18000
        running: true
        repeat: false
        onTriggered: root.check(false,
            "harness timed out in phase " + root.phase
                + "; eventServer=" + eventServer.active
                + "; requestServer=" + requestServer.active
                + "; live=" + source.live
                + "; available=" + source.available
                + "; lastError=" + source.lastError
                + "; eventAttempts=" + source._eventReconnectAttempt
                + "; received=" + JSON.stringify(root.commandsReceived)
                + "; completed=" + JSON.stringify(root.commandsCompleted)
        )
    }
}
