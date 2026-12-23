.pragma library

const clockId = "io.github.coastlinesec.hyprshelld.time";
const monitorId = "io.github.coastlinesec.hyprshelld.system-monitor";
const keyboardId = "io.github.coastlinesec.hyprshelld.keyboard-layout";
const regionNames = ["start", "center", "end"];

// A dormant package protects the entire containing layout in ComponentConfig1.
function describe(snapshot, catalog) {
    const regions = snapshot?.layouts?.bars?.main?.regions;
    if (!regions || !snapshot.instances || !snapshot.components)
        return null;

    const packages = new Map(Array.from(catalog || [], entry => [entry.id, entry]));
    const result = { start: [], center: [], end: [], protectedLayout: false, revision: snapshot.revision,
        copyCounts: {Monitor: 0, Keyboard: 0}, canDuplicate: Object.keys(snapshot.instances).length < 512 };
    for (const region of regionNames) {
        // A QVariantList from Configd is an iterable Qt sequence.
        const ids = regions[region];
        if (!ids || typeof ids !== "object" || !Number.isInteger(ids.length))
            return null;
        for (const id of ids) {
            const instance = snapshot.instances[id];
            const desired = snapshot.components[instance?.componentId];
            const entry = packages.get(instance?.componentId);
            const current = !!desired && !!entry && desired.packageDigest === entry.packageDigest;
            if (!current)
                result.protectedLayout = true;
            const factory = entry?.origin === "system" ? entry.runtime?.factory || "" : "";
            const copyKind = instance?.componentId === monitorId && factory === "system-monitor" ? "Monitor"
                : instance?.componentId === keyboardId && factory === "keyboard-layout" ? "Keyboard" : "";
            if (copyKind && current && entry.activationSupported !== false && desired.enabled && instance.enabled)
                ++result.copyCounts[copyKind];
            const isClock = instance?.componentId === clockId && factory === "time";
            let settings = instance?.settings;
            if (isClock && settings && current) {
                // Config1 normally returns normalized values. Also accept sparse
                // instance settings using the defaults of the installed package.
                const defaults = {};
                for (const definition of Array.from(entry.settingsDefinitions || [])) {
                    if (definition.scope === "instance" && definition.defaultValue !== undefined)
                        defaults[definition.key] = definition.defaultValue;
                }
                settings = Object.assign(defaults, settings);
            }
            const mode = isClock && settings ? settings.displayMode || "time" : "";
            const name = mode === "time" ? qsTranslate("BarWidgetOrder", "Time")
                : mode === "date" ? qsTranslate("BarWidgetOrder", "Date") : entry?.name || instance?.componentId || id;
            result[region].push({
                id: id,
                name: copyKind === "Keyboard" && settings?.keyboard ? name + " · " + settings.keyboard : name,
                factory: factory,
                deviceOptions: ["audio", "microphone", "bluetooth", "media", "active-window", "keyboard-layout",
                    "keep-awake", "night-light", "scratch-pad", "weather", "system-monitor", "network", "power",
                    "privacy-indicator"].includes(factory)
                    && entry.settingsDefinitions?.length > 0,
                settings: settings,
                clockMode: mode,
                copyKind: copyKind,
                region: region,
                position: result[region].length + 1,
                instanceEnabled: instance?.enabled === true,
                packageEnabled: desired?.enabled === true,
                available: current && entry.activationSupported !== false,
                enabled: current && entry.activationSupported !== false && desired.enabled && instance.enabled
            });
        }
    }
    return result;
}

function clockRow(order, id) {
    if (!order || order.protectedLayout)
        return null;
    for (const region of regionNames) {
        const row = order[region].find(item => item.id === id);
        if (row && row.available && row.packageEnabled && row.clockMode)
            return row;
    }
    return null;
}

function clockPeers(order, id) {
    const anchor = clockRow(order, id);
    if (!anchor || !["time", "date"].includes(anchor.clockMode))
        return [];
    const otherMode = anchor.clockMode === "time" ? "date" : "time";
    return order.start.concat(order.center, order.end).filter(row =>
        row.available && row.packageEnabled && row.clockMode === otherMode);
}

function placedClock(snapshot, order, id) {
    const row = clockRow(order, id);
    if (!row || !snapshot || order.revision !== snapshot.revision
            || snapshot.instances?.[id]?.componentId !== clockId
            || snapshot.layouts?.bars?.main?.regions?.[row.region]?.[row.position - 1] !== id)
        return null;
    return row;
}

function freshInstanceId(snapshot, id) {
    return typeof id === "string" && /^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/.test(id)
        && !snapshot.instances[id];
}

function placedCopyableWidget(snapshot, order, id) {
    const componentId = snapshot?.instances?.[id]?.componentId;
    if (!order || order.protectedLayout || !snapshot || snapshot.revision !== order.revision
            || !snapshot.components?.[componentId]?.enabled || !snapshot.instances[id]?.enabled)
        return null;
    for (const region of regionNames) {
        const row = order[region].find(item => item.id === id);
        if (row?.copyKind && row.enabled && componentId === (row.copyKind === "Monitor" ? monitorId : keyboardId)
                && snapshot.layouts?.bars?.main?.regions?.[region]?.[row.position - 1] === id)
            return row;
    }
    return null;
}

function duplicateWidget(snapshot, order, id, newId) {
    const row = placedCopyableWidget(snapshot, order, id);
    if (!row || !order.canDuplicate || !freshInstanceId(snapshot, newId))
        return null;
    const next = JSON.parse(JSON.stringify(snapshot));
    next.instances[newId] = JSON.parse(JSON.stringify(snapshot.instances[id]));
    next.layouts.bars.main.regions[row.region].splice(row.position, 0, newId);
    return next;
}

function removeWidget(snapshot, order, id) {
    const row = placedCopyableWidget(snapshot, order, id);
    if (!row || order.copyCounts[row.copyKind] < 2)
        return null;
    const next = JSON.parse(JSON.stringify(snapshot));
    next.layouts.bars.main.regions[row.region].splice(row.position - 1, 1);
    delete next.instances[id];
    return next;
}

function splitClock(snapshot, order, id, newId) {
    const row = placedClock(snapshot, order, id);
    if (row?.clockMode !== "date-time" || !freshInstanceId(snapshot, newId))
        return null;
    const next = JSON.parse(JSON.stringify(snapshot));
    const time = next.instances[id];
    next.instances[newId] = Object.assign({}, time, {
        settings: Object.assign({}, row.settings, { displayMode: "date" })
    });
    time.settings = Object.assign({}, row.settings, { displayMode: "time" });
    // Keep the original UUID on the time and insert the date on its saved side.
    const index = row.position - (row.settings.order === "date-first" ? 1 : 0);
    next.layouts.bars.main.regions[row.region].splice(index, 0, newId);
    return next;
}

function combineClocks(snapshot, order, anchorId, peerId) {
    const anchor = placedClock(snapshot, order, anchorId);
    const peer = placedClock(snapshot, order, peerId);
    if (!anchor || !peer || !((anchor.clockMode === "time" && peer.clockMode === "date")
            || (anchor.clockMode === "date" && peer.clockMode === "time")))
        return null;
    const next = JSON.parse(JSON.stringify(snapshot));
    const date = anchor.clockMode === "date" ? anchor.settings : peer.settings;
    const combined = Object.assign({}, anchor.settings, { displayMode: "date-time" });
    for (const key of ["dateStyle", "customDateFormat"]) {
        if (date[key] !== undefined)
            combined[key] = date[key];
    }
    next.instances[anchorId].settings = combined;
    next.layouts.bars.main.regions[peer.region].splice(peer.position - 1, 1);
    delete next.instances[peerId];
    return next;
}

function setClockVisible(snapshot, order, id, visible) {
    const row = placedClock(snapshot, order, id);
    if (!row || typeof visible !== "boolean" || row.instanceEnabled === visible)
        return null;
    const next = JSON.parse(JSON.stringify(snapshot));
    next.instances[id].enabled = visible;
    return next;
}

function neighbor(rows, index, step) {
    if ((step !== -1 && step !== 1) || !rows[index]?.enabled)
        return -1;
    for (let next = index + step; next >= 0 && next < rows.length; next += step) {
        if (rows[next].enabled)
            return next;
    }
    return -1;
}

function moved(snapshot, order, region, id, step) {
    if (!order || order.protectedLayout || !["start", "center", "end"].includes(region))
        return null;
    const rows = order[region];
    const from = rows.findIndex(row => row.id === id);
    const to = neighbor(rows, from, step);
    if (to < 0)
        return null;
    const result = JSON.parse(JSON.stringify(snapshot));
    const entries = result.layouts.bars.main.regions[region];
    if (entries[from] !== id || entries[to] !== rows[to].id)
        return null;
    entries[from] = rows[to].id;
    entries[to] = id;
    return result;
}

function transferred(snapshot, order, source, id, destination) {
    const regions = ["start", "center", "end"];
    if (!order || order.protectedLayout || source === destination
            || !regions.includes(source) || !regions.includes(destination))
        return null;
    const from = order[source].findIndex(row => row.id === id && row.enabled);
    if (from < 0)
        return null;
    const result = JSON.parse(JSON.stringify(snapshot));
    const placements = result.layouts.bars.main.regions;
    if (placements[source][from] !== id || placements[destination].includes(id))
        return null;
    placements[source].splice(from, 1);
    placements[destination].push(id);
    return result;
}
