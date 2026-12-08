.pragma library

// A dormant package protects the entire containing layout in ComponentConfig1.
function describe(snapshot, catalog) {
    const regions = snapshot?.layouts?.bars?.main?.regions;
    if (!regions || !snapshot.instances || !snapshot.components)
        return null;

    const packages = new Map(Array.from(catalog || [], entry => [entry.id, entry]));
    const result = { start: [], center: [], end: [], protectedLayout: false };
    for (const region of ["start", "center", "end"]) {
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
            result[region].push({
                id: id,
                name: entry?.name || instance?.componentId || id,
                factory: entry?.origin === "system" ? entry.runtime?.factory || "" : "",
                settings: instance?.settings,
                available: current && entry.activationSupported !== false,
                enabled: current && entry.activationSupported !== false && desired.enabled && instance.enabled
            });
        }
    }
    return result;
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
