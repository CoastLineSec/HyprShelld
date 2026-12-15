import QtQuick
import QtTest
import "../../src/bard/HyprlandWorkspaceProtocol.js" as Protocol
import "../../src/bard/WorkspaceProjection.js" as Projection

TestCase {
    name: "HyprlandWorkspaceProtocol"

    function monitor(id, name, activeId, activeName, focused) {
        return {
            id: id,
            name: name,
            focused: focused,
            activeWorkspace: {
                id: activeId,
                name: activeName
            },
            specialWorkspace: {
                id: 0,
                name: ""
            }
        };
    }

    function workspace(
        id,
        name,
        monitorName,
        monitorId,
        windows,
        persistent,
        hasFullscreen
    ) {
        return {
            id: id,
            name: name,
            monitor: monitorName,
            monitorID: monitorId,
            windows: windows,
            hasfullscreen: hasFullscreen === true,
            ispersistent: persistent === true,
            lastwindow: "0x0"
        };
    }

    function client(
        address,
        workspaceId,
        workspaceName,
        monitorId,
        focusHistoryId
    ) {
        return {
            address: address,
            workspace: {
                id: workspaceId,
                name: workspaceName
            },
            monitor: monitorId,
            mapped: true,
            hidden: false,
            visible: true,
            floating: false,
            fullscreen: 0,
            fullscreenHandler: "default",
            class: "org.example.Editor",
            initialClass: "org.example.Editor",
            title: "Editor",
            focusHistoryID: focusHistoryId
        };
    }

    function build(workspaces, monitors, clients, urgency, revision) {
        return Protocol.buildSnapshot(
            JSON.stringify(workspaces),
            JSON.stringify(monitors),
            JSON.stringify(clients),
            urgency || {},
            revision || 1
        );
    }

    function addressed(row, address, type) {
        if (row.id === null)
            delete row.id;
        return Object.assign(row, { address: address, type: type });
    }

    function addressedWorkspaceState(showSpecial) {
        const numbered = addressed({ id: 7, name: "Editing" }, "7", "normal");
        const named = addressed({ id: null, name: "Editing" }, "writing", "normal");
        const special = addressed({
            id: null, name: "special:scratchpad"
        }, "special:scratchpad", "special");
        const output = monitor(0, "DP-4", 7, "Editing", true);
        output.activeWorkspace = named;
        output.specialWorkspace = showSpecial
            ? special : { address: "", type: "", name: "" };

        const ordinaryWindow = client("abc", 7, "Editing", 0, 3);
        ordinaryWindow.workspace = numbered;
        const namedWindow = client("def", 0, "Editing", 0, 2);
        namedWindow.workspace = named;
        const specialWindow = client("aaa", 0, special.name, 0, 1);
        specialWindow.workspace = special;
        specialWindow.fullscreen = 1;

        return build(
            [
                addressed(workspace(7, numbered.name, "DP-4", 0, 1), "7", "normal"),
                addressed(workspace(null, named.name, "DP-4", 0, 1), "writing", "normal"),
                addressed(workspace(null, special.name, "DP-4", 0, 1, false, true),
                    "special:scratchpad", "special")
            ],
            [output],
            [ordinaryWindow, namedWindow, specialWindow]
        );
    }

    function twoWorkspaceState(clients) {
        return build(
            [
                workspace(1, "1", "DP-4", 0, 0, true),
                workspace(2, "writing", "DP-4", 0, 1)
            ],
            [monitor(0, "DP-4", 1, "1", true)],
            clients || []
        );
    }

    function test_activeWindowScopeAndVisibility() {
        const left = workspace(1, "1", "DP-1", 0, 1);
        const right = workspace(2, "2", "DP-2", 1, 2);
        right.lastwindow = "0xc";
        const a = Object.assign(client("a", 1, "1", 0, 0), {title: "A"});
        const b = Object.assign(client("b", 2, "2", 1, 1), {title: "B"});
        const c = Object.assign(client("c", 2, "2", 1, 2), {title: "C"});
        const monitors = [monitor(0, "DP-1", 1, "1", true), monitor(1, "DP-2", 2, "2", false)];
        function current(output, scope, showTitle = true) {
            const state = build([left, right], monitors, [a, b, c]);
            verify(state.ok);
            return Projection.activeWindow(state.snapshot, output, scope, showTitle);
        }
        compare(current("DP-1", "monitor").title, "A");
        compare(current("DP-2", "monitor").title, "C");
        compare(current("DP-2", "global").title, "A");
        compare(current("DP-2", "global", false).title, "");
        compare(current("DP-2", "invalid"), null);
        compare(current("missing", "global"), null);
        // The pointer entered DP-2's bar while the editor on DP-1 kept focus.
        monitors[0].focused = false;
        monitors[1].focused = true;
        compare(current("DP-2", "monitor").title, "C");
        compare(current("DP-2", "global").title, "A");
        compare(current("DP-1", "global").title, "A");
        monitors[0].focused = true;
        monitors[1].focused = false;
        c.hidden = true;
        compare(current("DP-2", "monitor").title, "B");
        b.mapped = false;
        compare(current("DP-2", "monitor"), null);
        a.visible = false;
        compare(current("DP-2", "global"), null);
        a.visible = true;
        b.mapped = true;
        b.focusHistoryID = 0;
        a.focusHistoryID = 1;
        monitors[0].focused = false;
        monitors[1].focused = true;
        compare(current("DP-1", "monitor").title, "A");
        compare(current("DP-1", "global").title, "B");
        b.focusHistoryID = 1;
        compare(current("DP-1", "global"), null);
    }

    function test_activeWindowUsesVisibleWorkspace() {
        const hidden = client("d", 2, "writing", 0, 0);
        const state = twoWorkspaceState([hidden]);
        verify(state.ok);
        compare(Projection.activeWindow(state.snapshot, "DP-4", "global", true), null);
        hidden.pinned = true;
        const pinned = twoWorkspaceState([hidden]);
        verify(pinned.ok);
        compare(Projection.activeWindow(pinned.snapshot, "DP-4", "global", true).title, "Editor");
        for (const showSpecial of [false, true]) {
            const addressed = addressedWorkspaceState(showSpecial).snapshot;
            const visible = addressed.clients[showSpecial ? 2 : 1];
            visible.active = true;
            visible.title = "Selected";
            compare(Projection.activeWindow(addressed, "DP-4", "monitor", true).title, "Selected");
        }
    }

    function test_applicationCloseTargets() {
        const a = Object.assign(client("ab", 1, "1", 0, 0), {pid: 40, stableId: "a01"});
        const b = Object.assign(client("cd", 1, "1", 0, 1), {pid: 41, stableId: "a02"});
        const state = twoWorkspaceState([a, b, Object.assign(client("ef", 1, "1", 0, 2), {pid: -1})]).snapshot;
        const targets = Protocol.applicationWindows(state);
        compare(targets.length, 2);
        verify(!("title" in targets[0]));
        const close = (rows, lua = false) => Protocol.applicationCloseCommands(state, lua, rows);
        compare(close(targets), ["closewindow stableid:a01", "closewindow stableid:a02"]);
        compare(close(targets, true)[0], 'hl.dsp.window.close({ window = "stableid:a01" })');
        compare(close([targets[0]]), []);
        compare(close([targets[1], targets[1]]), []);
        state.clients[0].title = "Another document";
        compare(close(targets).length, 2);
        for (const change of [{pid: 42}, {address: "0x11"}, {stableId: ""}, {stableId: "a02;exit"}, {key: "other"}])
            compare(close([Object.assign({}, targets[0], change), targets[1]]), []);
        state.clients[1].mapped = false;
        compare(close(targets), []);
    }

    function test_windowActionTarget() {
        const a = Object.assign(client("ab", 1, "1", 0, 0), {stableId: "1800001a"});
        const state = twoWorkspaceState([a]).snapshot;
        state.usingLua = true;
        const get = () => Projection.activeWindow(state, "DP-4", "monitor", true).target;
        const target = get();
        compare(target.stableId, "1800001a");
        verify(!("title" in target));
        state.clients[0].title = "Another tab";
        verify(Projection.sameWindowTarget(get(), target));
        for (const change of [{stableId: "1800001b"}, {address: "0xb"}, {workspaceId: 2},
                {monitorId: 1}, {floating: true}, {fullscreenMode: 1}, {usingLua: false}, {scope: "global"}]) {
            verify(!Projection.sameWindowTarget(get(), Object.assign({}, target, change)));
        }
        for (const invalid of ["", "0", "0x42", "a;killactive", "f".repeat(17), "2\n", 42, null]) {
            const bad = Object.assign({}, target, {stableId: invalid});
            verify(!Projection.sameWindowTarget(bad, bad));
            compare(Protocol.windowActionDispatch(true, bad, "close"), "");
        }
        state.clients[0].hidden = true;
        compare(Projection.activeWindow(state, "DP-4", "monitor", true), null);
    }

    function test_windowCommandsAreExplicitAndIdempotent() {
        const target = {stableId: "1800001a", workspaceId: 1, floating: false, fullscreenMode: 0};
        const run = (lua, action, other) => Protocol.windowActionDispatch(lua, target, action, other);
        compare(run(true, "maximize"),
            'hl.dsp.window.fullscreen({ window = "stableid:1800001a", mode = "maximized", action = "set" })');
        compare(run(true, "restore"), "");
        compare(run(false, "maximize"), "");
        target.fullscreenMode = 1;
        compare(run(true, "restore"),
            'hl.dsp.window.fullscreen({ window = "stableid:1800001a", mode = "maximized", action = "unset" })');
        compare(run(false, "restore"), "");
        compare(run(true, "maximize"), "");
        target.fullscreenMode = 2;
        verify(run(true, "restore").includes('mode = "fullscreen"'));
        compare(run(true, "float"), 'hl.dsp.window.float({ window = "stableid:1800001a", action = "enable" })');
        compare(run(false, "float"), "setfloating stableid:1800001a");
        compare(run(true, "tile"), "");
        target.floating = true;
        compare(run(true, "tile"), 'hl.dsp.window.float({ window = "stableid:1800001a", action = "disable" })');
        compare(run(false, "tile"), "settiled stableid:1800001a");
        compare(run(true, "float"), "");
        compare(run(false, "close"), "closewindow stableid:1800001a");
        compare(run(true, "close"), 'hl.dsp.window.close({ window = "stableid:1800001a" })');
        compare(run(true, "kill"), "");
        compare(run(false, "move", {id: 1}), "");
        compare(run(true, "move", {id: 2}),
            'hl.dsp.window.move({ window = "stableid:1800001a", workspace = "2", follow = false })');
        compare(run(false, "move", {id: -44, name: "écriture"}),
            "movetoworkspacesilent name:écriture,stableid:1800001a");
        compare(run(false, "move", {id: -44, name: "bad,address:0xa"}), "");
        compare(run(true, "move", {id: -44, name: 'say "hello"'}),
            'hl.dsp.window.move({ window = "stableid:1800001a", workspace = "name:say \\"hello\\"", follow = false })');
        compare(run(true, "move", {id: 4, special: true}), "");
    }

    function test_windowMoveRevalidatesWorkspace() {
        const state = addressedWorkspaceState(false).snapshot;
        state.usingLua = true;
        const target = {workspaceId: 7, monitorId: 0};
        const list = Projection.windowDestinations(state, target);
        compare(list.map(row => row.id), ["name:writing", 1]);
        verify(list[1].create);
        compare(Protocol.moveSelector(true, list[0]), "name:writing");
        compare(Projection.windowDestination(state, target, list[0]).id, "name:writing");
        state.workspaces[1].name = "Reassigned";
        compare(Projection.windowDestination(state, target, list[0]), null);
        state.workspaces.push({id: 1, monitorId: 1, monitorName: "DP-1", name: "1"});
        compare(Projection.windowDestination(state, target, list[1]), null);
        compare(Projection.windowDestinations(state, target).map(row => row.id), ["name:writing", 1, 2]);
        state.workspaces = state.workspaces.slice(0, 1);
        compare(Projection.windowDestinations(state, target).map(row => row.id), [1]);
    }

    function test_statusDialectIsAuthoritativeAndStrict() {
        let result = Protocol.parseStatus(
            '{"configProvider":"lua"}'
        );
        verify(result.ok);
        compare(result.configProvider, "lua");
        compare(result.usingLua, true);
        verify(Protocol.completeResponse(
            "j/status",
            '{"configProvider":"lua"}'
        ));

        result = Protocol.parseStatus(
            '{"configProvider":"hyprlang"}'
        );
        verify(result.ok);
        compare(result.usingLua, false);

        result = Protocol.parseStatus("unknown request\n");
        verify(result.ok);
        compare(result.configProvider, "legacy");
        compare(result.usingLua, false);

        verify(!Protocol.parseStatus('{"configProvider":').ok);
        verify(!Protocol.parseStatus('{"configProvider":"future"}').ok);
        verify(!Protocol.parseStatus("[]").ok);
        verify(!Protocol.completeResponse("j/status", "unknown"));
    }

    function test_completeResponseWaitsForAtomicUtf8Json() {
        const complete = '[{"name":"écriture"}]';
        verify(!Protocol.completeArrayPayload('[{"name":"é'));
        verify(Protocol.completeArrayPayload(complete));
        verify(Protocol.completeResponse("j/workspaces", complete));
        verify(!Protocol.completeResponse("j/workspaces", "{}"));
    }

    function test_validSnapshotNormalizesAndLinksEveryRow() {
        const result = twoWorkspaceState([
            client("ABC", 2, "writing", 0, 1)
        ]);
        verify(result.ok);
        compare(result.snapshot.monitors.length, 1);
        compare(result.snapshot.workspaces.length, 2);
        compare(result.snapshot.clients.length, 1);
        compare(result.snapshot.clients[0].address, "0xabc");
        compare(result.snapshot.clients[0].workspaceId, 2);
        compare(result.snapshot.clients[0].monitorId, 0);
        compare(result.snapshot.clients[0].visible, true);
        compare(result.snapshot.clients[0].floating, false);
        compare(result.snapshot.clients[0].fullscreenMode, 0);
        compare(result.snapshot.clients[0].fullscreenHandler, "default");
        compare(result.snapshot.workspaces[0].persistent, true);
        compare(result.snapshot.workspaces[0].hasFullscreen, false);
        compare(result.snapshot.workspaces[1].persistent, false);
        compare(result.snapshot.monitors[0].specialWorkspaceId, 0);
        compare(result.snapshot.monitors[0].visibleWorkspaceId, 1);
    }

    function test_addressSnapshotKeepsNumberedAndRenamedWorkspaces() {
        const result = addressedWorkspaceState(false);
        verify(result.ok, result.error);
        const snapshot = result.snapshot;
        compare(snapshot.monitors[0].activeWorkspaceId, "name:writing");
        compare(snapshot.monitors[0].specialWorkspaceId, 0);
        compare(snapshot.workspaces[0].id, 7);
        compare(snapshot.clients[0].workspaceId, 7);
        compare(snapshot.clients[1].workspaceId, "name:writing");

        const entries = Projection.project(snapshot, "DP-4");
        compare(entries.length, 2);
        compare(entries[0].numberLabel, "7");
        compare(entries[1].name, "Editing");
        compare(entries[1].active, true);
        compare(entries[1].applications[0].activationKey, "0xdef");
        compare(Projection.adjacentWorkspaceId(entries, 7, 1), "name:writing");
        compare(Projection.adjacentWorkspaceId(entries, "name:writing", -1), 7);
        compare(Protocol.findWorkspace(snapshot, "HDMI-A-1", "name:writing"), null);
        compare(Protocol.workspaceDispatch(true, snapshot.workspaces[0]),
            'hl.dsp.focus({ workspace = "7" })');
        compare(Protocol.workspaceDispatch(true, snapshot.workspaces[1]),
            'hl.dsp.focus({ workspace = "name:writing" })');
    }

    function test_specialAddressControlsCoveringModeAndUrgency() {
        const result = addressedWorkspaceState(true);
        verify(result.ok, result.error);
        const snapshot = result.snapshot;
        compare(snapshot.monitors[0].visibleWorkspaceId, "special:scratchpad");
        compare(Projection.project(snapshot, "DP-4").length, 2);
        compare(Protocol.visibleWorkspaceCoveringMode(snapshot, "DP-4"), 1);
        compare(Protocol.workspaceDispatch(true, snapshot.workspaces[2]),
            'hl.dsp.focus({ workspace = "special:scratchpad" })');

        const urgent = { "0xabc": 3, "0xdef": 3, "0xaaa": 3 };
        for (const event of [
            "workspace>>writing",
            "workspacev2>>writing,Editing",
            "focusedmon>>DP-4,writing",
            "focusedmonv2>>DP-4,writing"
        ]) {
            const remaining = Protocol.applyUrgentEvent(
                urgent, Protocol.parseEvent(event), snapshot
            );
            compare(remaining["0xdef"], undefined);
            compare(remaining["0xabc"], 3);
            compare(remaining["0xaaa"], 3);
        }
        const showingSpecial = Protocol.applyUrgentEvent(
            urgent, Protocol.parseEvent("activespecialv2>>special:scratchpad,special:scratchpad,DP-4"),
            snapshot
        );
        compare(showingSpecial["0xaaa"], undefined);
        compare(showingSpecial["0xdef"], 3);
        const hidingSpecial = Protocol.applyUrgentEvent(
            urgent, Protocol.parseEvent("activespecialv2>>,,DP-4"), snapshot
        );
        compare(hidingSpecial["0xaaa"], 3);
    }

    function test_pinnedWindowStaysWithItsPhysicalOutput() {
        const workspaces = [
            addressed(workspace(1, "1", "DP-4", 0, 1), "1", "normal"),
            addressed(workspace(2, "2", "HDMI-A-1", 1, 0), "2", "normal")
        ];
        const monitors = [
            monitor(0, "DP-4", 1, "1", true),
            monitor(1, "HDMI-A-1", 2, "2", false)
        ];
        monitors[0].activeWorkspace = addressed({ id: 1, name: "1" }, "1", "normal");
        monitors[1].activeWorkspace = addressed({ id: 2, name: "2" }, "2", "normal");
        const pinnedWindow = client("abc", 1, "1", 1, 0);
        pinnedWindow.workspace = addressed(pinnedWindow.workspace, "1", "normal");
        pinnedWindow.pinned = true;
        pinnedWindow.floating = true;

        const result = build(workspaces, monitors, [pinnedWindow]);
        verify(result.ok, result.error);
        compare(result.snapshot.clients[0].workspaceId, 2);
        compare(Projection.project(result.snapshot, "DP-4")[0].applications.length, 0);
        const applications = Projection.project(result.snapshot, "HDMI-A-1")[0].applications;
        compare(applications.length, 1);
        compare(applications[0].activationKey, "0xabc");

        pinnedWindow.pinned = false;
        verify(!build(workspaces, monitors, [pinnedWindow]).ok);
        pinnedWindow.pinned = true;
        pinnedWindow.monitor = 3;
        verify(!build(workspaces, monitors, [pinnedWindow]).ok);
    }

    function test_snapshotRejectsMalformedAndIncompleteRelations() {
        verify(!Protocol.buildSnapshot("[", "[]", "[]", {}, 1).ok);
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 0)],
            [],
            []
        ).ok);
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 0), {}],
            [monitor(0, "DP-4", 1, "1", true)],
            []
        ).ok);
        const invalidPersistent = workspace(1, "1", "DP-4", 0, 0);
        invalidPersistent.ispersistent = 0;
        verify(!build(
            [invalidPersistent],
            [monitor(0, "DP-4", 1, "1", true)],
            []
        ).ok);
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 0)],
            [monitor(0, "DP-4", 2, "2", true)],
            []
        ).ok);
        const missingSpecial = monitor(0, "DP-4", 1, "1", true);
        delete missingSpecial.specialWorkspace;
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 0)],
            [missingSpecial],
            []
        ).ok);
        const malformedSpecial = monitor(0, "DP-4", 1, "1", true);
        malformedSpecial.specialWorkspace = { id: -44, name: "writing" };
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 0)],
            [malformedSpecial],
            []
        ).ok);
        verify(!build(
            [workspace(1, "1", "DP-9", 9, 0)],
            [monitor(0, "DP-4", 1, "1", true)],
            []
        ).ok);
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 0)],
            [monitor(0, "DP-4", 1, "1", true)],
            [client("0xa", 2, "2", 0, 1)]
        ).ok);
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 1)],
            [monitor(0, "DP-4", 1, "1", true)],
            [client("0xa", 1, "stale-name", 0, 1)]
        ).ok);
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 1)],
            [monitor(0, "DP-4", 1, "1", true)],
            [client("0xa", 1, "1", 4, 1)]
        ).ok);

        const missingFullscreen = workspace(1, "1", "DP-4", 0, 1);
        delete missingFullscreen.hasfullscreen;
        verify(!build(
            [missingFullscreen],
            [monitor(0, "DP-4", 1, "1", true)],
            []
        ).ok);

        const malformedClient = client("0xa", 1, "1", 0, 1);
        delete malformedClient.visible;
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 1)],
            [monitor(0, "DP-4", 1, "1", true)],
            [malformedClient]
        ).ok);
        const invalidMode = client("0xa", 1, "1", 0, 1);
        invalidMode.fullscreen = 3;
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 1, false, true)],
            [monitor(0, "DP-4", 1, "1", true)],
            [invalidMode]
        ).ok);
        const unknownHandler = client("0xa", 1, "1", 0, 1);
        unknownHandler.fullscreen = 1;
        unknownHandler.fullscreenHandler = "future";
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 1, false, true)],
            [monitor(0, "DP-4", 1, "1", true)],
            [unknownHandler]
        ).ok);
        const floatingScrolling = client("0xa", 1, "1", 0, 1);
        floatingScrolling.fullscreen = 1;
        floatingScrolling.floating = true;
        floatingScrolling.fullscreenHandler = "scrolling";
        verify(!build(
            [workspace(1, "1", "DP-4", 0, 1, false, true)],
            [monitor(0, "DP-4", 1, "1", true)],
            [floatingScrolling]
        ).ok);

        const unmapped = client("0xa", 1, "stale-name", -1, 1);
        unmapped.mapped = false;
        verify(build(
            [workspace(1, "1", "DP-4", 0, 0)],
            [monitor(0, "DP-4", 1, "1", true)],
            [unmapped]
        ).ok);
    }

    function test_projectionRequiresARealMatchingActiveWorkspace() {
        const empty = Protocol.emptySnapshot();
        compare(Projection.project(
            empty,
            "DP-4"
        ).length, 0);

        const missing = {
            revision: 1,
            monitors: [{
                id: 0,
                name: "DP-4",
                focused: true,
                activeWorkspaceId: 9,
                activeWorkspaceName: "9"
            }],
            workspaces: [{
                id: 1,
                name: "1",
                monitorName: "DP-4",
                monitorId: 0,
                windowCount: 0,
                persistent: false,
                urgent: false
            }],
            clients: []
        };
        verify(!Projection.outputAvailable(missing, "DP-4"));
        compare(Projection.project(
            missing,
            "DP-4"
        ).length, 0);
    }

    function test_urgentBeforeOpenIsRetainedAndAttached() {
        const event = Protocol.parseEvent("urgent>>0xabc");
        let urgency = Protocol.applyUrgentEvent(
            {},
            event,
            Protocol.emptySnapshot()
        );
        compare(urgency["0xabc"], 3);

        let result = twoWorkspaceState([]);
        result = build(
            [
                workspace(1, "1", "DP-4", 0, 0),
                workspace(2, "writing", "DP-4", 0, 1)
            ],
            [monitor(0, "DP-4", 1, "1", true)],
            [],
            urgency
        );
        verify(result.ok);
        compare(result.urgentAddresses["0xabc"], 2);

        result = build(
            [
                workspace(1, "1", "DP-4", 0, 0),
                workspace(2, "writing", "DP-4", 0, 1)
            ],
            [monitor(0, "DP-4", 1, "1", true)],
            [client("0xabc", 2, "writing", 0, 1)],
            result.urgentAddresses
        );
        verify(result.ok);
        compare(result.snapshot.clients[0].urgent, true);
        compare(result.snapshot.workspaces[1].urgent, true);
    }

    function test_unknownUrgencyExpiresAndKnownClears() {
        let urgency = { "0xabc": 3 };
        for (let generation = 0; generation < 3; ++generation) {
            const result = twoWorkspaceState([]);
            const reconciled = Protocol.buildSnapshot(
                JSON.stringify([
                    workspace(1, "1", "DP-4", 0, 0),
                    workspace(2, "writing", "DP-4", 0, 1)
                ]),
                JSON.stringify([monitor(0, "DP-4", 1, "1", true)]),
                "[]",
                urgency,
                generation + 1
            );
            verify(result.ok);
            urgency = result.urgentAddresses;
        }
        compare(Object.keys(urgency).length, 0);

        urgency = { "0xabc": 3 };
        let snapshot = twoWorkspaceState([
            client("0xabc", 2, "writing", 0, 0)
        ]);
        verify(snapshot.ok);
        compare(Object.keys(snapshot.urgentAddresses).length, 0);

        urgency = Protocol.applyUrgentEvent(
            { "0xabc": 3 },
            Protocol.parseEvent("closewindow>>abc"),
            Protocol.emptySnapshot()
        );
        compare(Object.keys(urgency).length, 0);
    }

    function test_preexistingUrgencyIsIntentionallyUnknowable() {
        const result = twoWorkspaceState([
            client("0xabc", 2, "writing", 0, 1)
        ]);
        verify(result.ok);
        compare(result.snapshot.clients[0].urgent, false);
        compare(result.snapshot.workspaces[1].urgent, false);
    }

    function test_irrelevantEventStormCannotInvalidateState() {
        for (let index = 0; index < 100; ++index) {
            verify(!Protocol.parseEvent(
                "windowtitlev2>>abc,title " + index
            ).relevant);
            verify(!Protocol.parseEvent(
                "minimize>>abc," + (index % 2)
            ).relevant);
        }
        verify(Protocol.parseEvent("openwindow>>abc,1,app,title").relevant);
        verify(Protocol.parseEvent("activewindowv2>>abc").relevant);
    }

    function test_exactStateInvalidationEventsArePinned() {
        const relevant = [
            "workspace", "workspacev2", "focusedmon", "focusedmonv2",
            "monitoradded", "monitoraddedv2", "monitorremoved",
            "monitorremovedv2", "createworkspace", "createworkspacev2",
            "destroyworkspace", "destroyworkspacev2", "moveworkspace",
            "moveworkspacev2", "renameworkspace", "changeworkspaceid",
            "openwindow", "closewindow", "movewindow", "movewindowv2",
            "changefloatingmode", "fullscreen", "activespecial",
            "activespecialv2", "minimized", "pin", "togglegroup",
            "moveintogroup", "moveoutofgroup", "activewindow",
            "activewindowv2", "urgent", "configreloaded"
        ];
        for (const name of relevant) {
            const event = Protocol.parseEvent(name + ">>ignored,payload");
            compare(event.valid, true, name);
            compare(event.relevant, true, name);
            const malformed = Protocol.parseEvent(name);
            compare(malformed.valid, false, name);
            compare(malformed.relevant, true, name);
        }
        for (const name of [
            "lockgroups", "windowtitle", "windowtitlev2", "minimize"
        ]) {
            compare(
                Protocol.parseEvent(name + ">>ignored").relevant,
                false,
                name
            );
        }
    }

    function test_coveringModeIsStrictPerOutputAndWorkspace() {
        const regularMonitor = monitor(0, "DP-4", 1, "1", true);
        const coveredWorkspace = workspace(
            1, "1", "DP-4", 0, 2, false, true
        );
        const scrollingMax = client("0xa", 1, "1", 0, 0);
        scrollingMax.fullscreen = 1;
        scrollingMax.fullscreenHandler = "scrolling";
        const defaultFullscreen = client("0xb", 1, "1", 0, 1);
        defaultFullscreen.fullscreen = 2;
        coveredWorkspace.lastwindow = "0xa";

        let result = build(
            [coveredWorkspace],
            [regularMonitor],
            [scrollingMax, defaultFullscreen]
        );
        verify(result.ok);
        compare(
            Protocol.visibleWorkspaceCoveringMode(
                result.snapshot, "DP-4"
            ),
            2
        );
        compare(
            Protocol.visibleWorkspaceCoveringMode(
                result.snapshot, "DP-9"
            ),
            0
        );

        const floatingMax = client("0xc", 1, "1", 0, 9);
        floatingMax.fullscreen = 1;
        floatingMax.floating = true;
        result = build(
            [coveredWorkspace],
            [regularMonitor],
            [scrollingMax, defaultFullscreen, floatingMax]
        );
        verify(result.ok);
        compare(
            Protocol.visibleWorkspaceCoveringMode(
                result.snapshot, "DP-4"
            ),
            1
        );

        const uncoveredWorkspace = workspace(
            1, "1", "DP-4", 0, 1, false, false
        );
        result = build(
            [uncoveredWorkspace],
            [regularMonitor],
            [floatingMax]
        );
        verify(result.ok);
        compare(
            Protocol.visibleWorkspaceCoveringMode(
                result.snapshot, "DP-4"
            ),
            0
        );
    }

    function test_coveringModeNeverGuessesBetweenAmbiguousClients() {
        const output = monitor(0, "DP-4", 1, "1", true);
        const covered = workspace(1, "1", "DP-4", 0, 2, false, true);
        covered.lastwindow = "0xff";
        const first = client("0xa", 1, "1", 0, 3);
        first.fullscreen = 1;
        const second = client("0xb", 1, "1", 0, 3);
        second.fullscreen = 2;

        let result = build([covered], [output], [first, second]);
        verify(result.ok);
        compare(
            Protocol.visibleWorkspaceCoveringMode(
                result.snapshot, "DP-4"
            ),
            0
        );

        covered.lastwindow = "0xb";
        result = build([covered], [output], [first, second]);
        verify(result.ok);
        compare(
            Protocol.visibleWorkspaceCoveringMode(
                result.snapshot, "DP-4"
            ),
            2
        );

        covered.lastwindow = "0xff";
        second.focusHistoryID = 2;
        result = build([covered], [output], [first, second]);
        verify(result.ok);
        compare(
            Protocol.visibleWorkspaceCoveringMode(
                result.snapshot, "DP-4"
            ),
            2
        );

        second.hidden = true;
        first.visible = false;
        result = build([covered], [output], [first, second]);
        verify(result.ok);
        compare(
            Protocol.visibleWorkspaceCoveringMode(
                result.snapshot, "DP-4"
            ),
            0
        );
    }

    function test_specialWorkspaceStrictlyWinsTheRegularWorkspace() {
        const output = monitor(0, "DP-4", 1, "1", true);
        output.specialWorkspace = { id: -44, name: "special:writing" };
        const regular = workspace(1, "1", "DP-4", 0, 1, false, true);
        const special = workspace(
            -44, "special:writing", "DP-4", 0, 1, false, true
        );
        const regularFullscreen = client("0xa", 1, "1", 0, 0);
        regularFullscreen.fullscreen = 2;
        const specialMax = client(
            "0xb", -44, "special:writing", 0, 1
        );
        specialMax.fullscreen = 1;

        const result = build(
            [regular, special],
            [output],
            [regularFullscreen, specialMax]
        );
        verify(result.ok);
        compare(result.snapshot.monitors[0].visibleWorkspaceId, -44);
        compare(
            Protocol.visibleWorkspaceCoveringMode(
                result.snapshot, "DP-4"
            ),
            1
        );
    }

    function test_dispatchCommandsAreExactAndRejectControls() {
        const workspace = { id: -44, name: 'write "docs"\\today' };
        compare(
            Protocol.workspaceDispatch(true, workspace),
            'hl.dsp.focus({ workspace = '
                + '"name:write \\"docs\\"\\\\today" })'
        );
        compare(
            Protocol.workspaceDispatch(false, { id: 2, name: "renamed" }),
            "workspace 2"
        );
        compare(
            Protocol.workspaceDispatch(true, { id: 2, name: "renamed" }),
            'hl.dsp.focus({ workspace = "2" })'
        );
        compare(
            Protocol.windowDispatch(true, "ABC"),
            'hl.dsp.focus({ window = "address:0xabc" })'
        );
        compare(
            Protocol.windowDispatch(false, "0xABC"),
            "focuswindow address:0xabc"
        );

        for (let code = 0; code <= 31; ++code) {
            compare(Protocol.workspaceDispatch(true, {
                id: -44,
                name: "bad" + String.fromCharCode(code) + "name"
            }), "");
            compare(Protocol.workspaceDispatch(false, {
                id: -44,
                name: "bad" + String.fromCharCode(code) + "name"
            }), "");
        }
        compare(Protocol.workspaceDispatch(true, {
            id: -44,
            name: "bad" + String.fromCharCode(127) + "name"
        }), "");
        compare(Protocol.workspaceDispatch(false, { id: 0, name: "0" }), "");
        compare(Protocol.windowDispatch(false, "not-an-address"), "");
    }
}
