.pragma library

function decode(payload) {
    try {
        const rows = JSON.parse(payload);
        return Array.isArray(rows) ? rows : null;
    } catch (error) {
        return null;
    }
}

// Retain visible window rectangles and the work area of each output. The compositor uses logical
// desktop coordinates, including negative origins on left or upper monitors.
function workspace(ref) {
    return ref?.address || (Number.isInteger(ref?.id) && ref.id !== 0 ? String(ref.id) : "");
}

function project(monitors, clients) {
    const outputs = Object.create(null);
    const byId = new Map();
    for (const monitor of monitors) {
        if (typeof monitor?.name !== "string" || !monitor.name || !workspace(monitor.activeWorkspace)
                || !Number.isInteger(monitor.id) || !Number.isFinite(monitor.x) || !Number.isFinite(monitor.y))
            continue;
        const reserved = monitor.reserved;
        const output = {
            x: monitor.x, y: monitor.y, windows: [],
            reserved: Array.isArray(reserved) && reserved.length === 4 && reserved.every(value => Number.isFinite(value) && value >= 0)
                ? reserved : null
        };
        outputs[monitor.name] = output;
        const active = workspace(monitor.activeWorkspace);
        const special = workspace(monitor.specialWorkspace);
        byId.set(monitor.id, { output, active, special });
    }
    for (const win of clients) {
        const monitor = byId.get(win?.monitor);
        if (!monitor || win.mapped !== true || win.hidden !== false || win.visible !== true)
            continue;
        const current = workspace(win.workspace);
        if (!current || (win.pinned !== true && current !== monitor.active && current !== monitor.special))
            continue;
        const at = win.at;
        const size = win.size;
        if (!Array.isArray(at) || !Array.isArray(size) || !Number.isFinite(at[0]) || !Number.isFinite(at[1])
                || !Number.isFinite(size[0]) || !Number.isFinite(size[1]) || size[0] <= 0 || size[1] <= 0)
            continue;
        monitor.output.windows.push({
            x: at[0] - monitor.output.x, y: at[1] - monitor.output.y,
            width: size[0], height: size[1],
            // Hyprland confines fullscreen windows to their output. Pinned
            // windows and ordinary floating windows can span adjacent outputs.
            spansOutputs: win.pinned === true || (win.floating === true && !win.fullscreen)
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

// Layer-shell places a non-exclusive standalone bar within the work area left
// by other exclusive surfaces. Use its prospective rectangle even while hidden.
function barOverlaps(outputs, name, edge, thickness, margin, width, height) {
    const output = outputs[name];
    if (!output?.reserved || width <= 0 || height <= 0 || thickness <= 0)
        return false;
    const [leftInset, topInset, rightInset, bottomInset] = output.reserved;
    let left = output.x + leftInset + margin;
    let right = output.x + width - rightInset - margin;
    let top = output.y + topInset + margin;
    let bottom = output.y + height - bottomInset - margin;
    switch (edge) {
    case "top": bottom = Math.min(bottom, top + thickness); break;
    case "bottom": top = Math.max(top, bottom - thickness); break;
    case "left": right = Math.min(right, left + thickness); break;
    case "right": left = Math.max(left, right - thickness); break;
    default: return false;
    }
    if (left >= right || top >= bottom)
        return false;
    // A visible floating window can straddle monitors. Its workspace is
    // selected on its owning monitor, but intersection uses desktop coordinates.
    return Object.values(outputs).some(source => source.windows.some(win => {
        if (source !== output && !win.spansOutputs)
            return false;
        const x = source.x + win.x;
        const y = source.y + win.y;
        return x < right && x + win.width > left && y < bottom && y + win.height > top;
    }));
}
