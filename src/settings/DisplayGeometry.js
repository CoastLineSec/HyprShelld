.pragma library

// The inventory contains the untransformed physical mode and the compositor's
// logical origin. Panel reservations never change the full output rectangle.
function inventoryKey(displays) {
    return JSON.stringify(displays.map(d => [d.selector, d.enabled, d.width, d.height,
        d.x, d.y, d.scale, d.transform, d.mirrorOf]));
}

const layoutFields = ["enabled", "mode", "scale", "transform", "position", "mirror"];

function rectangle(output, observed, saved, number, changed) {
    const position = /^([+-]?\d+)x([+-]?\d+)$/.exec(output.position);
    const mode = /^(\d+)x(\d+)(?:@.+)?$/.exec(output.mode);
    const physicalWidth = Number(mode?.[1]) || observed.width || 1920;
    const physicalHeight = Number(mode?.[2]) || observed.height || 1080;
    const scale = output.scale >= 0.25 ? output.scale : observed.scale || 1;
    const rotated = output.transform % 2 === 1;
    const current = !changed && observed.enabled === true && !observed.mirrorOf
        && Number.isFinite(observed.x) && Number.isFinite(observed.y);
    const pending = !position && !current;
    const differs = !changed && !!saved && (output.enabled !== observed.enabled
        || output.mirror !== (observed.mirrorOf || "")
        || (output.enabled && !output.mirror && (output.transform !== observed.transform
            || (position && (Number(position[1]) !== observed.x || Number(position[2]) !== observed.y))
            || physicalWidth !== observed.width || physicalHeight !== observed.height
            || Math.abs(scale - observed.scale) > 0.001)));
    return {
        id: String(output.id || output.selector), selector: output.selector, number,
        enabled: output.enabled === true, mirror: output.mirror || "", mirrored: !!output.mirror,
        x: position ? Number(position[1]) : current ? observed.x : 0,
        y: position ? Number(position[2]) : current ? observed.y : 0,
        width: Math.max(1, Math.round((rotated ? physicalHeight : physicalWidth) / scale)),
        height: Math.max(1, Math.round((rotated ? physicalWidth : physicalHeight) / scale)),
        automatic: !position, pending, differs, position: output.position,
        estimated: pending || (!mode && (!observed.width || !observed.height || saved && saved.mode !== output.mode))
            || (output.scale === "auto" && (!observed.scale || saved && saved.scale !== "auto"))
    };
}

function bounds(entries) {
    const left = Math.min(...entries.map(e => e.x));
    const top = Math.min(...entries.map(e => e.y));
    const right = Math.max(...entries.map(e => e.x + e.width));
    const bottom = Math.max(...entries.map(e => e.y + e.height));
    return {left, top, right, bottom, width: right - left, height: bottom - top};
}

function independent(e) {
    return e.enabled && !e.mirrored;
}

// Newly requested automatic positions have no compositor result yet. Estimate
// against placed screens without changing the token sent to Hyprland.
function estimate(entry, placed) {
    if (!placed.length)
        return;
    const b = bounds(placed);
    const centered = entry.position.startsWith("auto-center-");
    const vertical = entry.position.endsWith("up") || entry.position.endsWith("down");
    if (vertical) {
        entry.x = b.left + (centered ? Math.round((b.width - entry.width) / 2) : 0);
        entry.y = entry.position.endsWith("up") ? b.top - entry.height : b.bottom;
    } else {
        entry.x = entry.position.endsWith("left") ? b.left - entry.width : b.right;
        entry.y = b.top + (centered ? Math.round((b.height - entry.height) / 2) : 0);
    }
}

function project(outputs, topology, saved) {
    // An automatic origin depends on the entire arrangement, including
    // another screen's scale. An unrelated HDR or color edit is immaterial.
    const changed = saved.length > 0 && outputs.some(output => {
        const baseline = saved.find(d => d.selector === output.selector);
        return !baseline || layoutFields.some(key => output[key] !== baseline[key]);
    });
    const entries = outputs.map((output, i) => rectangle(output,
        topology.find(d => d.selector === output.selector) ?? {},
        saved.find(d => d.selector === output.selector), i + 1, changed));
    const placed = entries.filter(e => independent(e) && !e.pending);
    for (const entry of entries) {
        if (independent(entry) && entry.pending) {
            estimate(entry, placed);
            placed.push(entry);
        }
    }
    for (const entry of entries) {
        if (!entry.mirrored)
            continue;
        const target = placed.find(e => e.selector === entry.mirror);
        if (target) {
            entry.x = target.x;
            entry.y = target.y;
        }
    }
    return entries;
}

function fit(entries, width, height) {
    const visible = entries.filter(independent);
    const b = visible.length ? bounds(visible) : {left: 0, top: 0, width: 1, height: 1};
    const scale = Math.min(Math.max(1, width - 48) / b.width, Math.max(1, height - 32) / b.height);
    return {entries, minimumX: b.left, minimumY: b.top, scale,
        left: (width - b.width * scale) / 2, top: (height - b.height * scale) / 2};
}
