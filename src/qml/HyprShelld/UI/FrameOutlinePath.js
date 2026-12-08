.pragma library

// The popout and the opening must agree on the straight portion of the top
// edge. A thick frame on a small output can leave only a slot above the dock.
function openingMetrics(width, height, barHeight, rail, rounding, dockEdge, attached, length, depth, shoulderRadius) {
    const dockWidth = dockEdge === "bottom" && !attached ? length : 0;
    const dockHeight = dockEdge === "bottom" && !attached ? depth : 0;
    const attachedEdge = attached ? dockEdge : "";
    const dockRail = Math.max(rail, depth);
    const left = attachedEdge === "left" ? dockRail : rail;
    const right = width - (attachedEdge === "right" ? dockRail : rail);
    const top = Math.min(height, Math.max(barHeight, rail));
    const bottom = height - (attachedEdge === "bottom" ? dockRail : rail);
    const dockLeft = (width - dockWidth) / 2;
    const dockTop = bottom - dockHeight;
    const compact = right - left < dockWidth || bottom - top < dockHeight;
    const halfHeight = Math.max(0, (bottom - top) / 2);
    const sideRoom = Math.max(0, dockWidth > 0 ? dockLeft - left : (right - left) / 2);
    const sideRadius = Math.min(shoulderRadius, dockHeight / 2, sideRoom / 2, halfHeight);
    const radius = Math.max(0, compact
        ? Math.min(rounding, (right - left) / 2, (dockTop - top) / 2)
        : Math.min(rounding, halfHeight, sideRoom - sideRadius));

    // Dockd paints an attached band all the way to the screen edge. Trim the
    // outer frame under it, leaving one shared pixel for fractional scaling.
    const outerLeft = attachedEdge === "left" ? Math.max(0, depth - 1) : 0;
    const outerRight = attachedEdge === "right" ? width - Math.max(0, depth - 1) : width;
    const outerBottom = attachedEdge === "bottom" ? height - Math.max(0, depth - 1) : height;
    return {left, right, top, bottom, dockLeft, dockTop, dockWidth, dockHeight, compact, sideRadius, radius,
        outerLeft, outerRight, outerBottom};
}

function popoutArea(m) {
    const start = Math.ceil(m.left + m.radius);
    return Qt.rect(start, m.top, Math.max(0, Math.floor(m.right - m.radius) - start),
        Math.max(0, Math.floor(m.dockTop - m.top) - 1));
}

// A corner spans both rails. Its lower limit follows the actual dock
// footprint and the bottom inner corner of this output.
function cornerArea(m, preferredWidth, rounding) {
    const span = Math.max(0, m.right - m.left);
    const covered = cornerWidth(span, preferredWidth, rounding);
    const besideDock = covered <= (span - m.dockWidth) / 2;
    const limit = m.compact ? m.dockTop - m.radius : besideDock
        ? m.bottom - Math.max(m.radius, m.sideRadius) : Math.min(m.dockTop, m.bottom - m.radius);
    return Qt.rect(m.left, m.top, span, Math.max(0, Math.floor(limit - m.top) - 1));
}

function cornerWidth(span, preferredWidth, radius) {
    return Math.max(0, Math.min(preferredWidth, Math.floor(span - Math.min(radius, span / 2) - 16)));
}

// Use the final widget width to choose a row. The choice stays stable as
// both objects animate. A narrow adjacent strip cannot fit a readable title.
function needsSecondRow(m, radius, anchor, widgetSide, bannerSide, preferredWidth) {
    const span = Math.max(0, m.right - m.left);
    if (widgetSide === bannerSide)
        return true;
    const room = widgetSide === "center"
        ? (bannerSide === "left" ? anchor - m.left : m.right - anchor) - preferredWidth / 2
        : span - cornerWidth(span, preferredWidth, radius);
    return room < 144 + 32;
}

function cornerPanel(widgetRect, widgetSide, bannerRect, bannerSide, side, metrics) {
    const widget = widgetSide === side && widgetRect && widgetRect.height > 0 ? widgetRect : null;
    const banner = bannerSide === side && bannerRect && bannerRect.height > 0 ? bannerRect : null;
    const rect = widget || banner;
    if (!rect || rect.width <= 0)
        return null;
    const height = (widget ? widget.height : 0) + (banner ? banner.height : 0);
    const bottom = metrics.top + height;
    const lowerEdge = metrics.compact ? metrics.dockTop : metrics.bottom;
    return {x: rect.x, width: rect.width, height, bottom,
        shoulder: Math.min(16, Math.floor(height / 2), Math.floor(rect.width / 2)),
        tip: Math.min(14, Math.floor(height / 2), Math.floor(rect.width / 2)),
        foot: Math.max(0, Math.min(metrics.radius, Math.floor(rect.width / 2),
            lowerEdge - metrics.radius - bottom))};
}

function widgetContour(rect, side, shoulder, tip, corner, bannerBelow, lowerBanner) {
    if (!rect || rect.width <= 0 || rect.height <= 0)
        return {x: 0, y: 0, width: 0, height: 0, leftShoulder: 0, rightShoulder: 0,
            bottomLeftRadius: 0, bottomRightRadius: 0, leftFoot: 0, rightFoot: 0, clipHeight: 0};
    const left = side === "left", right = side === "right";
    const s = corner ? corner.shoulder : shoulder;
    const t = corner ? corner.tip : tip;
    const foot = corner ? corner.foot : 0;
    // A step that continues below a widget fills its former rounded tip.
    const coversLeft = lowerBanner && lowerBanner.left <= rect.left && lowerBanner.right > rect.left;
    const coversRight = lowerBanner && lowerBanner.right >= rect.right && lowerBanner.left < rect.right;
    return {x: rect.x, y: rect.y, width: rect.width, height: corner ? corner.height : rect.height,
        leftShoulder: left ? 0 : s, rightShoulder: right ? 0 : s,
        bottomLeftRadius: left || coversLeft ? 0 : t, bottomRightRadius: right || coversRight ? 0 : t,
        leftFoot: left ? foot : 0, rightFoot: right ? foot : 0,
        clipHeight: rect.height + (bannerBelow ? 0 : foot)};
}

// Coordinates are in logical pixels. Both native control surfaces paint
// slightly beyond their openings, so stacking order and fractional scaling
// cannot reveal a seam or let this layer obscure the controls.
function path(width, height, barHeight, m, rounding, crestRadius, cutoutSize,
              panel, shoulder, tip, leftPanel, rightPanel, upperWidget, lowerBanner) {
    if (width <= 0 || height <= 0)
        return "";

    const barBottom = Math.min(height, barHeight);
    const {top, bottom, left, right, dockTop, dockLeft, dockWidth, radius} = m;
    if (m.outerLeft >= m.outerRight || m.outerBottom <= barBottom - 1)
        return "";
    const dockRight = dockLeft + dockWidth;
    const outer = ["M", m.outerLeft, Math.max(0, barBottom - 1), "H", m.outerRight, "V", m.outerBottom, "H", m.outerLeft, "Z"];

    if (lowerBanner && lowerBanner.height > 0 && upperWidget && upperWidget.height > 0) {
        addOffsetOpening(outer, m, upperWidget, lowerBanner, crestRadius);
        addDockAperture(outer, width, height, barBottom, m, cutoutSize);
        return outer.join(" ");
    }

    if (m.compact) {
        addRoundedOpening(outer, left, top, right, dockTop, rounding, panel, shoulder, tip, leftPanel, rightPanel);
        if (dockWidth > 0 && dockTop <= top) {
            addRoundedOpening(outer, left, top, dockLeft, bottom, rounding);
            addRoundedOpening(outer, dockRight, top, right, bottom, rounding);
        }
        addDockAperture(outer, width, height, barBottom, m, cutoutSize);
        return outer.join(" ");
    }

    const opening = ["M", leftPanel ? leftPanel.x + leftPanel.width + leftPanel.shoulder : left + radius, top];
    addTopPanel(opening, panel, shoulder, tip);
    addRightCorner(opening, right, top, radius, rightPanel);
    opening.push("V", bottom - radius, "A", radius, radius, 0, 0, 1, right - radius, bottom);
    if (dockWidth > 0)
        addDockContour(opening, m, crestRadius);
    opening.push("H", left + radius, "A", radius, radius, 0, 0, 1, left, bottom - radius);
    addLeftCorner(opening, left, top, radius, leftPanel);
    opening.push("Z");

    const commands = outer.concat(opening);
    addDockAperture(commands, width, height, barBottom, m, cutoutSize);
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

// The whole side stack is one contour. Its outer corners meet the side
// rail, and the top shoulder meets the bar throughout either animation.
function addRightCorner(commands, right, top, radius, panel) {
    if (!panel) {
        commands.push("H", right - radius, "A", radius, radius, 0, 0, 1, right, top + radius);
        return;
    }
    const {x, shoulder, tip, foot, bottom} = panel;
    commands.push("H", x - shoulder, "A", shoulder, shoulder, 0, 0, 1, x, top + shoulder,
        "V", bottom - tip, "A", tip, tip, 0, 0, 0, x + tip, bottom,
        "H", right - foot, "A", foot, foot, 0, 0, 1, right, bottom + foot);
}

function addLeftCorner(commands, left, top, radius, panel) {
    if (!panel) {
        commands.push("V", top + radius, "A", radius, radius, 0, 0, 1, left + radius, top);
        return;
    }
    const {width, shoulder, tip, foot, bottom} = panel;
    const x = left + width;
    commands.push("V", bottom + foot, "A", foot, foot, 0, 0, 1, left + foot, bottom,
        "H", x - tip, "A", tip, tip, 0, 0, 0, x, bottom - tip,
        "V", top + shoulder, "A", shoulder, shoulder, 0, 0, 1, x + shoulder, top);
}

function addRoundedOpening(commands, left, top, right, bottom, rounding, panel, shoulder, tip, leftPanel, rightPanel) {
    if (right <= left || bottom <= top)
        return;
    const r = Math.min(rounding, (right - left) / 2, (bottom - top) / 2);
    commands.push("M", leftPanel ? left + leftPanel.width + leftPanel.shoulder : left + r, top);
    addTopPanel(commands, panel, shoulder, tip);
    addRightCorner(commands, right, top, r, rightPanel);
    commands.push("V", bottom - r, "A", r, r, 0, 0, 1, right - r, bottom,
        "H", left + r, "A", r, r, 0, 0, 1, left, bottom - r);
    addLeftCorner(commands, left, top, r, leftPanel);
    commands.push("Z");
}

// Above a second-row banner, the widget leaves two openings. Walk from
// left to right across them; an opening cut off by the banner becomes its
// own rounded pocket. Mirroring places the same step on the other side.
function addOffsetOpening(path, m, widget, banner, crestRadius) {
    const bottom = m.compact ? m.dockTop : m.bottom;
    const mirrored = banner.left === m.left;
    const reflect = x => m.left + m.right - x;
    const widgetLeft = mirrored ? reflect(widget.right) : widget.left;
    const widgetRight = mirrored ? reflect(widget.left) : widget.right;
    const bannerLeft = mirrored ? reflect(banner.right) : banner.left;
    const seam = widget.bottom;
    const lowerOpening = [[m.left, seam]];
    function draw(points, hasDock) {
        if (mirrored)
            points = points.reverse().map(([x, y]) => [reflect(x), y]);
        addRoundedLoop(path, points, m, bottom, hasDock && m.dockWidth > 0, crestRadius);
    }
    for (const [left, right] of [[m.left, widgetLeft], [widgetRight, m.right]]) {
        if (right <= left)
            continue;
        const pocket = [[left, seam], [left, m.top], [right, m.top], [right, seam]];
        if (left < bannerLeft)
            lowerOpening.push(...pocket);
        else
            draw(pocket, false);
    }
    lowerOpening.push([bannerLeft, seam], [bannerLeft, banner.bottom],
        [m.right, banner.bottom], [m.right, bottom], [m.left, bottom]);
    draw(lowerOpening, !m.compact);
}

function addRoundedLoop(path, points, m, bottom, hasDock, crestRadius) {
    const distinct = points.filter(([x, y], index) =>
        index === 0 || x !== points[index - 1][0] || y !== points[index - 1][1]);
    const corners = distinct.filter((point, index) => {
        const before = distinct[(index + distinct.length - 1) % distinct.length];
        const after = distinct[(index + 1) % distinct.length];
        return before[0] !== after[0] && before[1] !== after[1];
    });
    for (let index = 0; index < corners.length; ++index) {
        const [x, y] = corners[index];
        const [beforeX, beforeY] = corners[(index + corners.length - 1) % corners.length];
        const [afterX, afterY] = corners[(index + 1) % corners.length];
        const inX = Math.sign(x - beforeX), inY = Math.sign(y - beforeY);
        const outX = Math.sign(afterX - x), outY = Math.sign(afterY - y);
        const clockwise = inX * outY - inY * outX > 0;
        const desired = x === m.left || x === m.right ? m.radius : clockwise ? 16 : 14;
        const radius = Math.min(desired, (Math.abs(x - beforeX) + Math.abs(y - beforeY)) / 2,
            (Math.abs(afterX - x) + Math.abs(afterY - y)) / 2);
        path.push(index ? "L" : "M", x - inX * radius, y - inY * radius,
            "A", radius, radius, 0, 0, clockwise ? 1 : 0, x + outX * radius, y + outY * radius);
        if (hasDock && y === bottom && afterY === bottom && afterX < x)
            addDockContour(path, m, crestRadius);
    }
    path.push("Z");
}

function addDockContour(path, m, crestRadius) {
    const crest = Math.min(crestRadius, m.dockHeight / 2);
    const dockRight = m.dockLeft + m.dockWidth;
    const {dockLeft, dockTop, bottom, sideRadius} = m;
    path.push("H", dockRight + sideRadius, "Q", dockRight, bottom, dockRight, bottom - sideRadius,
        "V", dockTop + crest, "Q", dockRight, dockTop, dockRight - crest, dockTop,
        "H", dockLeft + crest, "Q", dockLeft, dockTop, dockLeft, dockTop + crest,
        "V", bottom - sideRadius, "Q", dockLeft, bottom, dockLeft - sideRadius, bottom);
}

function addDockAperture(commands, width, height, barBottom, m, cutoutSize) {
    if (m.dockHeight < cutoutSize || cutoutSize <= 0)
        return;
    const inset = (m.dockHeight - cutoutSize) / 2;
    const left = Math.max(0, m.dockLeft + inset);
    const top = m.dockTop + inset;
    const clippedTop = Math.max(barBottom - 1, 0, top);
    const bottom = Math.min(height, top + cutoutSize);
    if (bottom > clippedTop)
        commands.push("M", left, clippedTop, "H", width - left, "V", bottom, "H", left, "Z");
}

// Transform the straight segments and circular arcs of a frame opening from
// bar-relative coordinates to the physical screen. The default path is kept
// as authored. Reflections also reverse the sweep of a circular corner.
function onEdge(path, edge, width, height) {
    if (!path || edge === "top")
        return path;
    const point = (x, y) => edge === "bottom" ? [x, height - y]
        : edge === "left" ? [y, x] : [width - y, x];
    const tokens = path.split(" ");
    const output = [];
    let x = 0, y = 0, i = 0;
    const next = () => Number(tokens[i++]);
    while (i < tokens.length) {
        const op = tokens[i++];
        switch (op) {
        case "M": case "L":
            x = next(); y = next(); output.push(op, ...point(x, y));
            break;
        case "H":
            x = next(); output.push("L", ...point(x, y));
            break;
        case "V":
            y = next(); output.push("L", ...point(x, y));
            break;
        case "Q": {
            const control = point(next(), next());
            x = next(); y = next(); output.push("Q", ...control, ...point(x, y));
            break;
        }
        case "A": {
            const rx = next(), ry = next(), rotation = next(), large = next(), sweep = next();
            x = next(); y = next();
            output.push("A", rx, ry, rotation, large, edge === "right" ? sweep : 1 - sweep, ...point(x, y));
            break;
        }
        case "Z":
            output.push("Z");
            break;
        }
    }
    return output.join(" ");
}

// A dock parallel to a side rail can share that rail while the bar and its
// temporary panels keep their own independently oriented contour.
function dockJoin(width, height, edge, rail, length, depth, shoulder, crest, cutout) {
    if (length <= 0 || depth <= 0)
        return "";
    const span = edge === "left" || edge === "right" ? height : width;
    const left = (span - length) / 2, right = span - left;
    const s = Math.min(shoulder, depth / 2, Math.max(0, left - rail));
    const r = Math.min(crest, depth / 2, length / 2);
    const inner = rail + depth;
    const path = ["M", left-s, rail, "Q", left, rail, left, rail+s, "V", inner-r,
        "Q", left, inner, left+r, inner, "H", right-r, "Q", right, inner, right, inner-r,
        "V", rail+s, "Q", right, rail, right+s, rail, "V", Math.max(0, rail-1),
        "H", left-s, "Z"];
    const inset = (depth - cutout) / 2;
    if (cutout > 0 && cutout <= depth && length > 2 * inset)
        path.push("M", left+inset, rail+inset, "H", right-inset, "V", inner-inset,
            "H", left+inset, "Z");
    return onEdge(path.join(" "), edge, width, height);
}
