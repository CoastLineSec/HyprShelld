.pragma library

function decode(payload) {
    try {
        const rows = JSON.parse(payload);
        return Array.isArray(rows) ? rows : null;
    } catch (error) {
        return null;
    }
}

// Retain the geometry needed to place this dock. The compositor uses logical
// desktop coordinates, including negative origins on left or upper monitors.
function workspace(ref) {
    return ref?.address || String(ref?.id ?? "");
}

function project(monitors, clients) {
    const outputs = Object.create(null);
    const byId = new Map();
    for (const monitor of monitors) {
        if (!monitor?.name || !Number.isInteger(monitor.id) || !Number.isFinite(monitor.x) || !Number.isFinite(monitor.y))
            continue;
        const output = { x: monitor.x, y: monitor.y, windows: [] };
        outputs[monitor.name] = output;
        const active = workspace(monitor.activeWorkspace);
        const special = workspace(monitor.specialWorkspace);
        byId.set(monitor.id, { output, active, special });
    }
    for (const win of clients) {
        const monitor = byId.get(win?.monitor);
        if (!monitor || !win.mapped || win.hidden)
            continue;
        const current = workspace(win.workspace);
        if (!win.pinned && (!current || (current !== monitor.active && current !== monitor.special)))
            continue;
        const at = win.at;
        const size = win.size;
        if (!Array.isArray(at) || !Array.isArray(size) || !Number.isFinite(at[0]) || !Number.isFinite(at[1])
                || !Number.isFinite(size[0]) || !Number.isFinite(size[1]) || size[0] <= 0 || size[1] <= 0)
            continue;
        monitor.output.windows.push({
            x: at[0] - monitor.output.x, y: at[1] - monitor.output.y,
            width: size[0], height: size[1]
        });
    }
    return outputs;
}

function overlaps(output, edge, thickness, width, height) {
    if (!output || width <= 0 || height <= 0)
        return false;
    return output.windows.some(win => {
        if (win.x + win.width <= 0 || win.x >= width || win.y + win.height <= 0 || win.y >= height)
            return false;
        switch (edge) {
        case "top": return win.y < thickness;
        case "right": return win.x + win.width > width - thickness;
        case "bottom": return win.y + win.height > height - thickness;
        case "left": return win.x < thickness;
        default: return false;
        }
    });
}
