.pragma library

const captureDistance = 8;
const releaseDistance = 12;

function spanOverlap(a, length, b, otherLength) {
    return Math.min(a + length, b + otherLength) - Math.max(a, b);
}

function placement(x, y, raw, others) {
    let overlaps = false;
    let corner = false;
    let sharedEdge = false;
    for (const other of others) {
        const dx = spanOverlap(x, raw.width, other.x, other.width);
        const dy = spanOverlap(y, raw.height, other.y, other.height);
        if (dx > 0 && dy > 0)
            overlaps = true;
        else if (dx === 0 && dy === 0)
            corner = true;
        else if ((dx === 0 && dy > 0) || (dy === 0 && dx > 0))
            sharedEdge = true;
    }
    const cornerOnly = corner && !sharedEdge && !overlaps;
    return {x, y, overlaps, cornerOnly, valid: !overlaps && !cornerOnly,
        xGuide: null, yGuide: null, xTarget: null, yTarget: null};
}

function candidates(raw, others, zoom, previous, axis, size) {
    const matches = [null];
    const length = raw[size];
    for (const other of others) {
        const start = other[axis];
        const end = start + other[size];
        function add(value, guide, adjacent) {
            const position = Math.round(value);
            const held = previous?.[axis + "Target"] === other.id
                && previous?.[axis + "Guide"] === guide && previous?.[axis] === position;
            const distance = Math.abs(raw[axis] - position) * zoom;
            if (distance <= (held ? releaseDistance : captureDistance))
                matches.push({position, guide, adjacent, other, held, distance});
        }
        add(start - length, start, true);
        add(end, end, true);
        add(start, start, false);
        add(end - length, end, false);
        add((start + end - length) / 2, (start + end) / 2, false);
    }
    return matches;
}

// Always measure from the pointer's unsnapped position. Previous guides only
// widen the release distance for a contact that is still physically possible.
function solve(raw, others, zoom, previous, bypass) {
    const freeX = Math.round(raw.x);
    const freeY = Math.round(raw.y);
    if (bypass || !(zoom > 0))
        return placement(freeX, freeY, raw, others);

    // Equal distances resolve by stable output ID rather than discovery order.
    const targets = others.slice().sort((a, b) => a.id < b.id ? -1 : a.id > b.id ? 1 : 0);
    const horizontal = candidates(raw, targets, zoom, previous, "x", "width");
    const vertical = candidates(raw, targets, zoom, previous, "y", "height");
    let best = null;
    let bestRank = 0;
    let bestDistance = Infinity;
    for (const h of horizontal) {
        for (const v of vertical) {
            // Align or center only along a shared edge. Two perpendicular
            // contacts can come from different screens in an inside corner.
            if (!h?.adjacent && !v?.adjacent)
                continue;
            if (h && v && (!h.adjacent || !v.adjacent) && h.other !== v.other)
                continue;
            const x = h?.position ?? freeX;
            const y = v?.position ?? freeY;
            if (h?.adjacent && spanOverlap(y, raw.height, h.other.y, h.other.height) <= 0)
                continue;
            if (v?.adjacent && spanOverlap(x, raw.width, v.other.x, v.other.width) <= 0)
                continue;

            // Keep existing contacts first, then prefer a second guide and
            // finally minimize the pointer correction in canvas pixels.
            const rank = (h?.held ? 3 : 0) + (v?.held ? 3 : 0) + (h ? 1 : 0) + (v ? 1 : 0);
            const distance = (h?.distance ?? 0) ** 2 + (v?.distance ?? 0) ** 2;
            if (rank < bestRank || (rank === bestRank && distance >= bestDistance))
                continue;
            const candidate = placement(x, y, raw, targets);
            if (!candidate.valid)
                continue;
            candidate.xGuide = h?.guide ?? null;
            candidate.yGuide = v?.guide ?? null;
            candidate.xTarget = h?.other.id ?? null;
            candidate.yTarget = v?.other.id ?? null;
            best = candidate;
            bestRank = rank;
            bestDistance = distance;
        }
    }
    return best ?? placement(freeX, freeY, raw, targets);
}
