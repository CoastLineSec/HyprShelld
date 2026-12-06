.pragma library

// Coordinates are in logical pixels. Both native control surfaces paint
// slightly beyond their openings, so stacking order and fractional scaling
// cannot reveal a seam or let this layer obscure the controls.
function path(width, height, barHeight, rail, rounding, dock, shoulderRadius, crestRadius, cutoutSize) {
    if (width <= 0 || height <= 0)
        return "";

    const barBottom = Math.min(height, barHeight);
    const top = Math.min(height, Math.max(barHeight, rail));
    const bottom = height - rail;
    const left = rail;
    const right = width - rail;
    const outer = ["M", 0, Math.max(0, barBottom - 1), "H", width, "V", height, "H", 0, "Z"];
    const dockLeft = (width - dock) / 2;
    const dockRight = dockLeft + dock;
    const dockTop = bottom - dock;

    // A thick rail can leave less room than the dock on compact outputs.
    // Preserve its actual button opening even where the rails meet.
    if (right - left < dock || bottom - top < dock) {
        addRoundedOpening(outer, left, top, right, dockTop, rounding);
        if (dock > 0 && dockTop <= top) {
            addRoundedOpening(outer, left, top, dockLeft, bottom, rounding);
            addRoundedOpening(outer, dockRight, top, right, bottom, rounding);
        }
        addDockAperture(outer, width, height, barBottom, dockTop, dock, cutoutSize);
        return outer.join(" ");
    }

    // The screen corners and dock shoulders share the horizontal space on
    // very narrow outputs. Their curves must never cross.
    const halfHeight = (bottom - top) / 2;
    const sideRoom = dockLeft - left;
    const sideRadius = Math.min(shoulderRadius, dock / 2, sideRoom / 2, halfHeight);
    const radius = Math.min(rounding, halfHeight, sideRoom - sideRadius);
    const crest = Math.min(crestRadius, dock / 2);
    const opening = [
        "M", left + radius, top,
        "H", right - radius, "A", radius, radius, 0, 0, 1, right, top + radius,
        "V", bottom - radius, "A", radius, radius, 0, 0, 1, right - radius, bottom
    ];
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

function addRoundedOpening(commands, left, top, right, bottom, rounding) {
    if (right <= left || bottom <= top)
        return;
    const r = Math.min(rounding, (right - left) / 2, (bottom - top) / 2);
    commands.push("M", left + r, top, "H", right - r, "A", r, r, 0, 0, 1, right, top + r,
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
