.pragma library
.import "HyprlandWorkspaceProtocol.js" as Protocol

function valuesOf(model) {
    if (!model)
        return [];
    if (Array.isArray(model))
        return model;
    if (model.values !== undefined)
        return Array.from(model.values || []);
    return Array.from(model);
}

function displayName(workspace) {
    const rawName = String(workspace && workspace.name || "");
    if (!(workspace && workspace.address) && rawName.startsWith("name:"))
        return rawName.slice(5);
    return rawName.length > 0
        ? rawName
        : String(workspace && workspace.id !== undefined
            ? workspace.id
            : "");
}

function isNormalWorkspaceOnOutput(workspace, outputName) {
    return workspace
        && workspace.monitorName === String(outputName || "")
        && !(workspace.special ?? String(workspace.name || "").startsWith("special:"));
}

function compareWorkspaces(left, right) {
    const leftNumbered = left.id >= 0;
    const rightNumbered = right.id >= 0;

    if (leftNumbered && rightNumbered)
        return left.id - right.id;
    if (leftNumbered !== rightNumbered)
        return leftNumbered ? -1 : 1;

    const byName = displayName(left).localeCompare(displayName(right));
    if (byName !== 0)
        return byName;
    if (typeof left.id === "number" && typeof right.id === "number")
        return left.id - right.id;
    return String(left.id).localeCompare(String(right.id));
}

function monitorForOutput(snapshot, outputName) {
    if (!snapshot)
        return null;
    const monitors = valuesOf(snapshot.monitors);
    const name = String(outputName || "");
    for (let index = 0; index < monitors.length; ++index) {
        if (monitors[index] && monitors[index].name === name)
            return monitors[index];
    }
    return null;
}

function find(snapshot, outputName, workspaceId) {
    if (!snapshot)
        return null;
    const workspaces = valuesOf(snapshot.workspaces);
    const id = Protocol.workspaceKey(workspaceId);
    for (let index = 0; index < workspaces.length; ++index) {
        const workspace = workspaces[index];
        if (isNormalWorkspaceOnOutput(workspace, outputName)
                && workspace.id === id) {
            return workspace;
        }
    }
    return null;
}

function outputAvailable(snapshot, outputName) {
    const monitor = monitorForOutput(snapshot, outputName);
    if (!monitor
            || Protocol.workspaceKey(monitor.activeWorkspaceId) === null
            || String(monitor.activeWorkspaceName || "").length === 0) {
        return false;
    }

    const activeWorkspace = find(
        snapshot,
        outputName,
        monitor.activeWorkspaceId
    );
    return activeWorkspace !== null
        && activeWorkspace.name === monitor.activeWorkspaceName;
}

// Live focus belongs to one output. Other outputs retain a window only
// while it still belongs to their visible workspace.
function activeWindow(snapshot, outputName, scope, showTitle) {
    const output = monitorForOutput(snapshot, outputName);
    if (!output || (scope !== "monitor" && scope !== "global"))
        return null;

    // Crossing onto a bar can move the focused monitor without changing
    // the active window. Keep both targets stable under the pointer.
    const active = snapshot.clients.find(client => client.active);
    const monitor = scope === "global"
        ? snapshot.monitors.find(item => item.id === active?.monitorId) : output;
    if (!monitor)
        return null;
    const workspace = Protocol.findWorkspace(snapshot, monitor.name, monitor.visibleWorkspaceId);
    if (!workspace || workspace.name !== monitor.visibleWorkspaceName)
        return null;

    const candidates = snapshot.clients.filter(client =>
        client.mapped && !client.hidden && client.visible && client.monitorId === monitor.id
        && (client.workspaceId === workspace.id || (client.pinned && !workspace.special)));
    let selected = candidates.find(client => client.active);
    if (!selected && scope === "monitor") {
        selected = candidates.find(client => client.address === workspace.lastWindowAddress);
        if (!selected) {
            for (const client of candidates) {
                if (client.focusHistoryId >= 0 && (!selected || client.focusHistoryId < selected.focusHistoryId))
                    selected = client;
            }
        }
    }
    if (!selected)
        return null;
    return {
        target: {
            address: selected.address,
            stableId: selected.stableId,
            monitorId: selected.monitorId,
            workspaceId: selected.workspaceId,
            floating: selected.floating,
            fullscreenMode: selected.fullscreenMode,
            usingLua: snapshot.usingLua,
            scope: scope
        },
        applicationId: selected.applicationId,
        initialApplicationId: selected.initialApplicationId,
        title: showTitle === true ? selected.title : ""
    };
}

// Preserve the menu the user opened across title-only updates. Never let a
// changed mode turn a pending Maximize click into Restore, or Float into Tile.
function sameWindowTarget(current, target) {
    return !!current && !!target && Protocol.validStableId(current.stableId)
        && current.scope === target.scope && current.usingLua === target.usingLua
        && current.stableId === target.stableId && current.address === target.address
        && current.monitorId === target.monitorId && current.workspaceId === target.workspaceId
        && current.fullscreenMode === target.fullscreenMode && current.floating === target.floating;
}

function windowDestinations(snapshot, target) {
    if (!snapshot || !target)
        return [];
    const others = snapshot.workspaces.filter(ws => ws.id !== target.workspaceId
        && Protocol.moveSelector(snapshot.usingLua, ws));
    others.sort((a, b) => Number(a.monitorId !== target.monitorId)
        - Number(b.monitorId !== target.monitorId) || compareWorkspaces(a, b));
    const result = others.map(ws => {
        const name = displayName(ws);
        const address = ws.address || (ws.id > 0 ? String(ws.id) : "");
        // A numbered and a named workspace may have identical display names.
        let label = address && address !== name ? address + " · " + name : name;
        if (snapshot.monitors.length > 1)
            label += " · " + ws.monitorName;
        return {id: ws.id, name: ws.name, address: ws.address, monitorId: ws.monitorId, label};
    });

    // A fresh desktop can have only one workspace. Offer the lowest unused
    // positive number so Move is useful there too.
    const used = new Set(snapshot.workspaces.map(ws => ws.id));
    let next = 1;
    while (used.has(next))
        ++next;
    result.push({id: next, name: String(next), address: "", create: true,
        label: qsTr("New workspace %1").arg(next)});
    return result;
}

function windowDestination(snapshot, target, choice) {
    if (!choice)
        return null;
    return windowDestinations(snapshot, target).find(ws => ws.id === choice.id
        && ws.name === choice.name && ws.address === choice.address
        && ws.monitorId === choice.monitorId && ws.create === choice.create) ?? null;
}

function clientsForWorkspace(snapshot, workspaceId) {
    if (!snapshot)
        return [];
    return valuesOf(snapshot.clients).filter(client => {
        return client
            && client.mapped === true
            && client.workspaceId === workspaceId;
    });
}

function initialFor(label) {
    const normalized = String(label || "").trim();
    return normalized.length > 0 ? normalized.charAt(0).toUpperCase() : "?";
}

function applicationDescriptor(client, index, resolveApplication) {
    const rawId = String(client && client.applicationId || "");
    const resolved = resolveApplication
        ? (resolveApplication(rawId) || {})
        : {};
    const resolvedKey = String(resolved.key || rawId || "application")
        .toLowerCase();
    const label = String(resolved.label || rawId || "Application");
    const activationKey = String(client && client.address || "");

    return {
        key: resolvedKey,
        itemKey: resolvedKey + ":" + (activationKey || String(index)),
        activationKey: activationKey,
        label: label,
        iconSource: String(resolved.iconSource || ""),
        fallbackInitial: String(
            resolved.fallbackInitial || initialFor(label)
        ),
        active: Boolean(client && client.active),
        count: 1,
        activatable: activationKey.length > 0
    };
}

function projectApplications(clients, active, resolveApplication) {
    const source = valuesOf(clients);
    const projected = [];

    for (let index = 0; index < source.length; ++index) {
        const descriptor = applicationDescriptor(
            source[index],
            index,
            resolveApplication
        );

        if (active) {
            projected.push(descriptor);
            continue;
        }

        let existingIndex = -1;
        for (let candidate = 0; candidate < projected.length; ++candidate) {
            if (projected[candidate].key === descriptor.key) {
                existingIndex = candidate;
                break;
            }
        }

        if (existingIndex < 0) {
            descriptor.itemKey = descriptor.key;
            projected.push(descriptor);
            continue;
        }

        const existing = projected[existingIndex];
        const count = existing.count + 1;
        if (descriptor.active && !existing.active) {
            descriptor.itemKey = descriptor.key;
            descriptor.count = count;
            projected[existingIndex] = descriptor;
        } else {
            existing.count = count;
        }
    }

    if (!active)
        return projected;

    return projected.filter(application => application.active).concat(
        projected.filter(application => !application.active)
    );
}

function project(snapshot, outputName, options) {
    if (!outputAvailable(snapshot, outputName))
        return [];

    const settings = options || {};
    const monitor = monitorForOutput(snapshot, outputName);
    const resolveApplication = settings.resolveApplication;
    let projected = valuesOf(snapshot.workspaces)
        .filter(workspace => {
            return isNormalWorkspaceOnOutput(workspace, outputName);
        })
        .sort(compareWorkspaces)
        .map(workspace => {
            const id = workspace.id;
            const active = id === monitor.activeWorkspaceId;
            const clients = clientsForWorkspace(snapshot, id);
            const applications = settings.showApplications === false
                ? []
                : projectApplications(
                    clients,
                    active,
                    resolveApplication
                );
            const name = displayName(workspace);
            return {
                key: "workspace:" + String(id),
                workspaceId: id,
                name: name,
                numberLabel: id >= 0 ? String(id) : name,
                active: active,
                urgent: Boolean(workspace.urgent),
                occupied: Number(workspace.windowCount) > 0
                    || clients.length > 0,
                applications: applications
            };
        });

    if (settings.occupiedOnly)
        projected = projected.filter(entry => entry.active || entry.occupied);

    return projected;
}

function adjacentWorkspaceId(entries, activeWorkspaceId, direction) {
    const workspaces = valuesOf(entries).filter(entry => {
        return entry && Protocol.workspaceKey(entry.workspaceId) !== null;
    });
    const activeId = Protocol.workspaceKey(activeWorkspaceId);
    const activeIndex = workspaces.findIndex(entry => {
        return Protocol.workspaceKey(entry.workspaceId) === activeId;
    });
    if (activeIndex < 0)
        return null;

    const step = direction < 0 ? -1 : 1;
    const targetIndex = activeIndex + step;
    if (targetIndex < 0 || targetIndex >= workspaces.length)
        return null;
    return Protocol.workspaceKey(workspaces[targetIndex].workspaceId);
}
