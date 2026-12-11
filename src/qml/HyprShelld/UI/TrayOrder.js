.pragma library

// Registration tokens are short-lived action targets. Preferences use only
// application IDs. Equal IDs share one rank while retaining their own actions.
function ordered(items, order) {
    const positions = new Map();
    for (const id of order)
        positions.set(id, positions.size);
    const rows = Array.from(items);
    for (const row of rows) {
        if (!positions.has(row.id))
            positions.set(row.id, positions.size);
    }
    return rows.sort((a, b) => positions.get(a.id) - positions.get(b.id));
}

function ids(rows) {
    return Array.from(new Set(rows.map(row => row.id)));
}

// Keep saved positions for applications which are currently offline. Only
// the user's reordering action records the running IDs.
function move(appIds, saved, id, target) {
    const active = Array.from(appIds);
    const from = active.indexOf(id);
    const to = active.indexOf(target);
    if (from < 0 || to < 0 || from === to)
        return null;
    active.splice(from, 1);
    active.splice(to, 0, id);
    const running = new Set(active);
    const result = [];
    let i = 0;
    for (const key of saved)
        result.push(running.has(key) ? active[i++] : key);
    return result.concat(active.slice(i));
}
