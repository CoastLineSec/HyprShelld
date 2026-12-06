.pragma library

// The popout and the opening must agree on the straight portion of the top
// edge. A thick frame on a small output can leave only a slot above the dock.
function openingMetrics(width, height, barHeight, rail, rounding, dock, shoulderRadius) {
    const left = rail;
    const right = width - rail;
    const top = Math.min(height, Math.max(barHeight, rail));
    const bottom = height - rail;
    const dockLeft = (width - dock) / 2;
    const dockTop = bottom - dock;
    const compact = right - left < dock || bottom - top < dock;
    const halfHeight = Math.max(0, (bottom - top) / 2);
    const sideRoom = Math.max(0, dockLeft - left);
    const sideRadius = Math.min(shoulderRadius, dock / 2, sideRoom / 2, halfHeight);
    const radius = Math.max(0, compact
        ? Math.min(rounding, (right - left) / 2, (dockTop - top) / 2)
        : Math.min(rounding, halfHeight, sideRoom - sideRadius));

    return {left, right, top, bottom, dockLeft, dockTop, compact, sideRadius, radius};
}

function popoutArea(width, height, barHeight, rail, rounding, dock, shoulderRadius) {
    const m = openingMetrics(width, height, barHeight, rail, rounding, dock, shoulderRadius);
    const start = Math.ceil(m.left + m.radius);
    return Qt.rect(start, m.top, Math.max(0, Math.floor(m.right - m.radius) - start),
        Math.max(0, Math.floor(m.dockTop - m.top) - 1));
}

// Coordinates are in logical pixels. Both native control surfaces paint
// slightly beyond their openings, so stacking order and fractional scaling
// cannot reveal a seam or let this layer obscure the controls.
function path(width, height, barHeight, rail, rounding, dock, shoulderRadius, crestRadius, cutoutSize,
              panel, shoulder, tip) {
    if (width <= 0 || height <= 0)
        return "";

    const barBottom = Math.min(height, barHeight);
    const m = openingMetrics(width, height, barHeight, rail, rounding, dock, shoulderRadius);
    const {top, bottom, left, right, dockTop, dockLeft, radius, sideRadius} = m;
    const dockRight = dockLeft + dock;
    const outer = ["M", 0, Math.max(0, barBottom - 1), "H", width, "V", height, "H", 0, "Z"];

    if (m.compact) {
        addRoundedOpening(outer, left, top, right, dockTop, rounding, panel, shoulder, tip);
        if (dock > 0 && dockTop <= top) {
            addRoundedOpening(outer, left, top, dockLeft, bottom, rounding);
            addRoundedOpening(outer, dockRight, top, right, bottom, rounding);
        }
        addDockAperture(outer, width, height, barBottom, dockTop, dock, cutoutSize);
        return outer.join(" ");
    }

    const crest = Math.min(crestRadius, dock / 2);
    const opening = ["M", left + radius, top];
    addTopPanel(opening, panel, shoulder, tip);
    opening.push("H", right - radius, "A", radius, radius, 0, 0, 1, right, top + radius,
        "V", bottom - radius, "A", radius, radius, 0, 0, 1, right - radius, bottom);
    if (dock > 0) {
        opening.push(
            "H", dockRight + sideRadius, "Q", dockRight, bottom, dockRight, bottom - sideRadius,
            "V", dockTop + crest, "Q", dockRight, dockTop, dockRight - crest, dockTop,
            "H", dockLeft + crest, "Q", dockLeft, dockTop, dockLeft, dockTop + crest,
            "V", bottom - sideRadius, "Q", dockLeft, bottom, dockLeft - sideRadius, bottom
        );
    }
    opening.push(
        "H", left + radius, "A", radius, radius, 0, 0, 1, left, bottom - radius,
        "V", top + radius, "A", radius, radius, 0, 0, 1, left + radius, top, "Z"
    );

    const commands = outer.concat(opening);
    addDockAperture(commands, width, height, barBottom, dockTop, dock, cutoutSize);
    return commands.join(" ");
}

// Trace the cutout clockwise, turning inward around the body. The frame
// paints this entire contour; there is no top border across the join.
function addTopPanel(commands, panel, shoulder, tip) {
    if (!panel || panel.width <= 0 || panel.height <= 0)
        return;
    const l = panel.x, r = l + panel.width;
    const t = panel.y, b = t + panel.height;
    commands.push(
        "H", l - shoulder, "A", shoulder, shoulder, 0, 0, 1, l, t + shoulder,
        "V", b - tip, "A", tip, tip, 0, 0, 0, l + tip, b,
        "H", r - tip, "A", tip, tip, 0, 0, 0, r, b - tip,
        "V", t + shoulder, "A", shoulder, shoulder, 0, 0, 1, r + shoulder, t);
}

function addRoundedOpening(commands, left, top, right, bottom, rounding, panel, shoulder, tip) {
    if (right <= left || bottom <= top)
        return;
    const r = Math.min(rounding, (right - left) / 2, (bottom - top) / 2);
    commands.push("M", left + r, top);
    addTopPanel(commands, panel, shoulder, tip);
    commands.push("H", right - r, "A", r, r, 0, 0, 1, right, top + r,
        "V", bottom - r, "A", r, r, 0, 0, 1, right - r, bottom,
        "H", left + r, "A", r, r, 0, 0, 1, left, bottom - r,
        "V", top + r, "A", r, r, 0, 0, 1, left + r, top, "Z");
}

function addDockAperture(commands, width, height, barBottom, dockTop, dockSize, cutoutSize) {
    if (dockSize < cutoutSize || cutoutSize <= 0)
        return;
    const left = Math.max(0, (width - cutoutSize) / 2);
    const top = dockTop + (dockSize - cutoutSize) / 2;
    const clippedTop = Math.max(barBottom - 1, 0, top);
    const bottom = Math.min(height, top + cutoutSize);
    if (bottom > clippedTop)
        commands.push("M", left, clippedTop, "H", width - left, "V", bottom, "H", left, "Z");
}
