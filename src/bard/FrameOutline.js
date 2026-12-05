.pragma library

// Coordinates are in logical pixels. Both native control surfaces paint
// slightly beyond their openings, so stacking order and fractional scaling
// cannot reveal a seam or let this layer obscure the controls.
function path(width, height, barHeight, rail, rounding, dockSize, crestRadius, cutoutSize) {
    if (width <= 0 || height <= 0)
        return "";

    const top = Math.min(height, barHeight);
    const bottom = height - rail;
    const left = rail;
    const right = width - rail;
    const outer = ["M", 0, Math.max(0, top - 1), "H", width, "V", height, "H", 0, "Z"];
    if (right <= left || bottom <= top)
        return outer.join(" ");

    const dock = Math.min(dockSize, right - left, bottom - top);
    const dockLeft = (width - dock) / 2;
    const dockRight = dockLeft + dock;
    // The screen corners and dock shoulders share the horizontal space on
    // very narrow outputs. Their curves must never cross.
    const radius = Math.max(0, Math.min(rounding, (bottom - top) / 2,
        dock > 0 ? (dockLeft - left) / 2 : (right - left) / 2));
    const sideRadius = Math.min(radius, dock / 2);
    const crest = Math.min(crestRadius, dock / 2);
    const dockTop = bottom - dock;
    const opening = [
        "M", left + radius, top,
        "H", right - radius, "Q", right, top, right, top + radius,
        "V", bottom - radius, "Q", right, bottom, right - radius, bottom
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
        "H", left + radius, "Q", left, bottom, left, bottom - radius,
        "V", top + radius, "Q", left, top, left + radius, top, "Z"
    );

    const commands = outer.concat(opening);
    if (dock === dockSize && dock >= cutoutSize && cutoutSize > 0) {
        const x = (width - cutoutSize) / 2;
        const y = dockTop + (dock - cutoutSize) / 2;
        commands.push("M", x, y, "h", cutoutSize, "v", cutoutSize, "h", -cutoutSize, "Z");
    }
    return commands.join(" ");
}
