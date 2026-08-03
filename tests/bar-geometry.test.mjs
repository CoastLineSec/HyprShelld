import assert from "node:assert/strict"
import test from "node:test"

import {
  DASH_PANEL_THICKNESS,
  barGeometryEquals,
  resolveBarGeometry,
  barReservedExtent,
  cornersAreUniform,
  edgeRectToMonitorRect,
  edgeRectToSurfaceRect,
  panelAnchors,
  panelOrientation,
} from "../src/bar/geometry.ts"
import {
  DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
} from "../src/dash/types.ts"
import {
  affectsAttachment,
  resolveMonitorAttachmentStatus,
} from "../src/services/hyprland/monitorAttachment.ts"

function resolveMonitorAttachment(monitors, clients) {
  return new Map(
    resolveMonitorAttachmentStatus(monitors, clients).map(
      ({ monitor, attachment }) => [monitor, attachment],
    ),
  )
}

function barGeometryFor(...args) {
  return resolveBarGeometry(...args).geometry
}

const MONITOR_WIDTH = 3440
const MONITOR_HEIGHT = 1440

function geometry(
  attachment,
  width = MONITOR_WIDTH,
  height = MONITOR_HEIGHT,
  floating = DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
  edge = "top",
) {
  return barGeometryFor(attachment, edge, { width, height }, floating)
}

function monitor(name, activeWorkspaceId) {
  return { name, activeWorkspaceId }
}

function client({
  workspaceId = 1,
  fullscreen = 0,
  mapped = true,
  hidden = false,
} = {}) {
  return { workspaceId, fullscreen, mapped, hidden }
}

test("no maximized window leaves every monitor floating", () => {
  const state = resolveMonitorAttachment(
    [monitor("DP-2", 1), monitor("DP-4", 3)],
    [client({ workspaceId: 1 }), client({ workspaceId: 3 })],
  )
  assert.equal(state.get("DP-2"), "floating")
  assert.equal(state.get("DP-4"), "floating")
})

test("a maximized window attaches only its own monitor", () => {
  const state = resolveMonitorAttachment(
    [monitor("DP-2", 1), monitor("DP-4", 3), monitor("HDMI-A-2", 2)],
    [client({ workspaceId: 3, fullscreen: 1 })],
  )
  assert.equal(state.get("DP-4"), "attached")
  assert.equal(state.get("DP-2"), "floating")
  assert.equal(state.get("HDMI-A-2"), "floating")
})

test("multiple monitors attach independently", () => {
  const state = resolveMonitorAttachment(
    [monitor("DP-2", 1), monitor("DP-4", 3)],
    [
      client({ workspaceId: 1, fullscreen: 1 }),
      client({ workspaceId: 3, fullscreen: 1 }),
    ],
  )
  assert.equal(state.get("DP-2"), "attached")
  assert.equal(state.get("DP-4"), "attached")
})

test("fullscreen does not use maximized attachment behavior", () => {
  const state = resolveMonitorAttachment(
    [monitor("DP-2", 1)],
    [client({ workspaceId: 1, fullscreen: 2 })],
  )
  assert.equal(state.get("DP-2"), "floating")
})

test("fullscreen takes precedence over maximized on the active workspace", () => {
  const [status] = resolveMonitorAttachmentStatus(
    [monitor("DP-2", 1)],
    [
      client({ workspaceId: 1, fullscreen: 1 }),
      client({ workspaceId: 1, fullscreen: 2 }),
    ],
  )
  assert.deepEqual(status, {
    monitor: "DP-2",
    activeWorkspaceId: 1,
    attachment: "floating",
    workspaceState: "fullscreen",
    reason: "active-workspace-fullscreen",
  })
})

test("fullscreen on an inactive workspace does not hide the active workspace", () => {
  const [status] = resolveMonitorAttachmentStatus(
    [monitor("DP-2", 1)],
    [client({ workspaceId: 9, fullscreen: 2 })],
  )
  assert.equal(status.workspaceState, "normal")
})

test("a requested fullscreen mode does not override the compositor-granted mode", () => {
  const state = resolveMonitorAttachment(
    [monitor("DP-2", 1)],
    [{
      ...client({ workspaceId: 1, fullscreen: 0 }),
      fullscreenClient: 1,
    }],
  )
  assert.equal(state.get("DP-2"), "floating")
})

test("a maximized window on an inactive workspace does not attach", () => {
  // The window still names this monitor, but it is not on screen.
  const state = resolveMonitorAttachment(
    [monitor("DP-2", 1)],
    [client({ workspaceId: 9, fullscreen: 1 })],
  )
  assert.equal(state.get("DP-2"), "floating")
})

test("switching to a workspace holding a maximized window attaches", () => {
  const clients = [client({ workspaceId: 9, fullscreen: 1 })]
  assert.equal(
    resolveMonitorAttachment([monitor("DP-2", 1)], clients).get("DP-2"),
    "floating",
  )
  assert.equal(
    resolveMonitorAttachment([monitor("DP-2", 9)], clients).get("DP-2"),
    "attached",
  )
})

test("unmapped or hidden maximized windows do not attach", () => {
  assert.equal(
    resolveMonitorAttachment(
      [monitor("DP-2", 1)],
      [client({ workspaceId: 1, fullscreen: 1, mapped: false })],
    ).get("DP-2"),
    "floating",
  )
  assert.equal(
    resolveMonitorAttachment(
      [monitor("DP-2", 1)],
      [client({ workspaceId: 1, fullscreen: 1, hidden: true })],
    ).get("DP-2"),
    "floating",
  )
})

test("closing or restoring the maximized window returns to floating", () => {
  const monitors = [monitor("DP-2", 1)]
  assert.equal(
    resolveMonitorAttachment(monitors, [
      client({ workspaceId: 1, fullscreen: 1 }),
    ]).get("DP-2"),
    "attached",
  )
  // closed
  assert.equal(
    resolveMonitorAttachment(monitors, []).get("DP-2"),
    "floating",
  )
  // restored to a normal window
  assert.equal(
    resolveMonitorAttachment(monitors, [
      client({ workspaceId: 1, fullscreen: 0 }),
    ]).get("DP-2"),
    "floating",
  )
})

test("a removed monitor has no attachment state", () => {
  const state = resolveMonitorAttachment(
    [monitor("DP-2", 1)],
    [client({ workspaceId: 3, fullscreen: 1 })],
  )
  assert.equal(state.has("DP-4"), false)
})

test("only events that can change on-screen maximized windows refresh", () => {
  for (const name of [
    "openwindow",
    "closewindow",
    "movewindow",
    "movewindowv2",
    "fullscreen",
    "workspace",
    "workspacev2",
    "focusedmon",
    "monitoradded",
    "monitorremoved",
  ])
    assert.equal(affectsAttachment(name), true, `${name} must refresh`)

  for (const name of [
    "activewindow",
    "activewindowv2",
    "windowtitle",
    "windowtitlev2",
    "activelayout",
    "submap",
    "screencast",
  ])
    assert.equal(affectsAttachment(name), false, `${name} must not refresh`)
})

test("floating geometry keeps outer spacing on every side", () => {
  const value = geometry("floating")
  assert.deepEqual(value.margins, {
    top: 8,
    right: 12,
    bottom: 8,
    left: 12,
  })
  assert.deepEqual(value.monitorRect, {
    x: 12,
    y: 8,
    width: MONITOR_WIDTH - 24,
    height: DASH_PANEL_THICKNESS,
  })
})

test("attached geometry is one full-width rectangle with no margin", () => {
  const value = geometry("attached")
  assert.deepEqual(value.margins, {
    top: 0,
    right: 0,
    bottom: 0,
    left: 0,
  })
  assert.deepEqual(value.monitorRect, {
    x: 0,
    y: 0,
    width: MONITOR_WIDTH,
    height: DASH_PANEL_THICKNESS,
  })
})

test("per-corner radii follow the attachment state", () => {
  assert.deepEqual(geometry("floating").corners, {
    topLeft: 18,
    topRight: 18,
    bottomRight: 18,
    bottomLeft: 18,
  })
})

test("attached geometry has four zero corner radii", () => {
  const corners = geometry("attached").corners
  assert.equal(corners.topLeft, 0)
  assert.equal(corners.topRight, 0)
  assert.equal(corners.bottomRight, 0)
  assert.equal(corners.bottomLeft, 0)
})

test("uniform corners are recognized so the glass can stay a rounded rect", () => {
  assert.equal(
    cornersAreUniform(geometry("floating").corners),
    true,
  )
  assert.equal(
    cornersAreUniform(geometry("attached").corners),
    true,
  )
})

test("attached state reserves exactly the bar so a window sits flush beneath it", () => {
  const floating = geometry("floating")
  const attached = geometry("attached")
  assert.equal(barReservedExtent(floating), 8 + DASH_PANEL_THICKNESS + 8)
  assert.equal(barReservedExtent(attached), DASH_PANEL_THICKNESS)
})

test("the reserved zone always ends where the bar ends", () => {
  // No hidden gap: whatever the state, the bottom of the reserved zone is the
  // bottom of the surface the bar draws.
  for (const attachment of ["floating", "attached"]) {
    const value = geometry(attachment)
    assert.equal(
      barReservedExtent(value),
      value.axisMargins.outer +
        value.thickness +
        value.axisMargins.inward,
    )
  }
})

test("a monitor too narrow for the margins publishes no geometry", () => {
  assert.equal(geometry("floating", 24), null)
  assert.equal(geometry("floating", 0), null)
  assert.equal(geometry("floating", Number.NaN), null)
  // Attached has no horizontal margin, so the same width still resolves.
  assert.equal(geometry("attached", 24)?.monitorRect.width, 24)
})

test("resolved geometry equality suppresses only true no-op updates", () => {
  assert.equal(
    barGeometryEquals(
      geometry("floating"),
      geometry("floating"),
    ),
    true,
  )
  assert.equal(
    barGeometryEquals(
      geometry("floating"),
      geometry("attached"),
    ),
    false,
  )
  assert.equal(
    barGeometryEquals(
      geometry("floating"),
      geometry("floating", MONITOR_WIDTH - 1),
    ),
    false,
  )
  assert.equal(barGeometryEquals(null, null), true)
  assert.equal(
    barGeometryEquals(null, geometry("floating")),
    false,
  )
})

test("custom symmetric and asymmetric margins resolve exactly", () => {
  const symmetric = geometry("floating", 2560, 1440, {
    margins: { top: 16, right: 20, bottom: 16, left: 20 },
    roundness: 10,
  })
  assert.deepEqual(symmetric.monitorRect, {
    x: 20,
    y: 16,
    width: 2520,
    height: 44,
  })
  assert.equal(barReservedExtent(symmetric), 76)

  const asymmetric = geometry("floating", 1920, 1080, {
    margins: { top: 3, right: 21, bottom: 9, left: 7 },
    roundness: 6,
  })
  assert.deepEqual(asymmetric.margins, {
    top: 3,
    right: 21,
    bottom: 9,
    left: 7,
  })
  assert.deepEqual(asymmetric.monitorRect, {
    x: 7,
    y: 3,
    width: 1892,
    height: 44,
  })
  assert.equal(barReservedExtent(asymmetric), 56)
})

test("zero margins and zero roundness remain a valid floating intent", () => {
  const value = geometry("floating", 800, 600, {
    margins: { top: 0, right: 0, bottom: 0, left: 0 },
    roundness: 0,
  })
  assert.deepEqual(value.monitorRect, {
    x: 0,
    y: 0,
    width: 800,
    height: 44,
  })
  assert.deepEqual(value.corners, {
    topLeft: 0,
    topRight: 0,
    bottomRight: 0,
    bottomLeft: 0,
  })
  assert.equal(value.attachment, "floating")
})

test("the largest valid roundness resolves without clamping", () => {
  const value = geometry("floating", 80, 120, {
    margins: { top: 1, right: 2, bottom: 3, left: 2 },
    roundness: 22,
  })
  assert.equal(value.corners.topLeft, 22)
})

test("geometry fails per monitor when stored intent cannot fit", () => {
  const floating = {
    margins: { top: 8, right: 12, bottom: 8, left: 12 },
    roundness: 18,
  }
  assert.deepEqual(
    resolveBarGeometry(
      "floating",
      "top",
      { width: 24, height: 1080 },
      floating,
    ),
    {
      state: "unavailable",
      reason: "primary-margins-exceed-monitor",
      geometry: null,
    },
  )
  assert.equal(
    resolveBarGeometry(
      "floating",
      "top",
      { width: 1080, height: 59 },
      floating,
    ).reason,
    "cross-margins-exceed-monitor",
  )
  assert.equal(
    resolveBarGeometry(
      "floating",
      "top",
      { width: 50, height: 1920 },
      { ...floating, roundness: 14 },
    ).reason,
    "roundness-exceeds-panel",
  )
})

test("portrait and landscape monitors resolve the same stored intent independently", () => {
  const floating = {
    margins: { top: 4, right: 9, bottom: 10, left: 13 },
    roundness: 12,
  }
  assert.equal(
    geometry("floating", 3440, 1440, floating).monitorRect.width,
    3418,
  )
  assert.equal(
    geometry("floating", 1080, 1920, floating).monitorRect.width,
    1058,
  )
})

test("attached geometry ignores floating customization", () => {
  const attached = geometry("attached", 3440, 1440, {
    margins: { top: 100, right: 200, bottom: 300, left: 400 },
    roundness: 22,
  })
  assert.deepEqual(attached.monitorRect, {
    x: 0,
    y: 0,
    width: 3440,
    height: 44,
  })
  assert.equal(barReservedExtent(attached), 44)
  assert.deepEqual(new Set(Object.values(attached.corners)), new Set([0]))
})

test("all four edges preserve physical margin meaning", () => {
  const floating = {
    margins: { top: 8, right: 12, bottom: 10, left: 14 },
    roundness: 18,
  }
  const expected = {
    top: {
      orientation: "horizontal",
      rect: { x: 14, y: 8, width: 3414, height: 44 },
      surface: { x: 14, y: 8, width: 3414, height: 44 },
      reserved: 62,
      anchors: ["top", "left", "right"],
    },
    bottom: {
      orientation: "horizontal",
      rect: { x: 14, y: 1386, width: 3414, height: 44 },
      surface: { x: 14, y: 8, width: 3414, height: 44 },
      reserved: 62,
      anchors: ["bottom", "left", "right"],
    },
    left: {
      orientation: "vertical",
      rect: { x: 14, y: 8, width: 44, height: 1422 },
      surface: { x: 14, y: 8, width: 44, height: 1422 },
      reserved: 70,
      anchors: ["left", "top", "bottom"],
    },
    right: {
      orientation: "vertical",
      rect: { x: 3384, y: 8, width: 44, height: 1422 },
      surface: { x: 14, y: 8, width: 44, height: 1422 },
      reserved: 70,
      anchors: ["right", "top", "bottom"],
    },
  }
  for (const edge of ["top", "bottom", "left", "right"]) {
    const value = geometry(
      "floating",
      MONITOR_WIDTH,
      MONITOR_HEIGHT,
      floating,
      edge,
    )
    assert.equal(value.orientation, expected[edge].orientation)
    assert.deepEqual(value.monitorRect, expected[edge].rect)
    assert.deepEqual(value.surfaceRect, expected[edge].surface)
    assert.equal(value.reservedExtent, expected[edge].reserved)
    assert.deepEqual(value.anchors, expected[edge].anchors)
  }
})

test("all attached endpoints fill one complete monitor edge", () => {
  const expected = {
    top: { x: 0, y: 0, width: 3440, height: 44 },
    bottom: { x: 0, y: 1396, width: 3440, height: 44 },
    left: { x: 0, y: 0, width: 44, height: 1440 },
    right: { x: 3396, y: 0, width: 44, height: 1440 },
  }
  for (const edge of ["top", "bottom", "left", "right"]) {
    const value = geometry(
      "attached",
      MONITOR_WIDTH,
      MONITOR_HEIGHT,
      DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
      edge,
    )
    assert.deepEqual(value.monitorRect, expected[edge])
    assert.equal(value.reservedExtent, 44)
    assert.equal(value.envelopeExtent, 44)
    assert.deepEqual(new Set(Object.values(value.corners)), new Set([0]))
  }
})

test("edge-local projection keeps bottom and right origins stable", () => {
  const bottom = {
    primary: 12,
    cross: 8,
    span: 1000,
    thickness: 44,
  }
  assert.deepEqual(
    edgeRectToMonitorRect("bottom", { width: 1024, height: 768 }, bottom),
    { x: 12, y: 716, width: 1000, height: 44 },
  )
  assert.deepEqual(
    edgeRectToSurfaceRect("bottom", 60, bottom),
    { x: 12, y: 8, width: 1000, height: 44 },
  )
  const right = {
    primary: 8,
    cross: 12,
    span: 752,
    thickness: 44,
  }
  assert.deepEqual(
    edgeRectToMonitorRect("right", { width: 1024, height: 768 }, right),
    { x: 968, y: 8, width: 44, height: 752 },
  )
  assert.deepEqual(
    edgeRectToSurfaceRect("right", 68, right),
    { x: 12, y: 8, width: 44, height: 752 },
  )
})

test("orientation and anchor helpers expose the accepted four-edge contract", () => {
  assert.equal(panelOrientation("top"), "horizontal")
  assert.equal(panelOrientation("bottom"), "horizontal")
  assert.equal(panelOrientation("left"), "vertical")
  assert.equal(panelOrientation("right"), "vertical")
  assert.deepEqual(panelAnchors("top"), ["top", "left", "right"])
  assert.deepEqual(panelAnchors("bottom"), ["bottom", "left", "right"])
  assert.deepEqual(panelAnchors("left"), ["left", "top", "bottom"])
  assert.deepEqual(panelAnchors("right"), ["right", "top", "bottom"])
})

// ── Span policy ───────────────────────────────────────────────────────────
// The Dash Panel fills its edge. A Dock is only as wide as its contents. Both
// resolve through the same function, because an attached Dock must square off
// and span the monitor exactly as the panel does.

const MARGINS = DEFAULT_DASH_PANEL_FLOATING_GEOMETRY

function contentMetrics(extent, alignment = "center", thickness = 56) {
  return { thickness, span: { kind: "content", extent, alignment } }
}

test("a content span is only as wide as it asks for", () => {
  const resolved = barGeometryFor(
    "floating",
    "bottom",
    { width: MONITOR_WIDTH, height: MONITOR_HEIGHT },
    MARGINS,
    contentMetrics(400),
  )
  assert.equal(resolved.edgeRect.span, 400)
  assert.equal(resolved.monitorRect.width, 400)
  assert.equal(
    resolved.primarySpan,
    MONITOR_WIDTH,
    "the monitor's own span is still reported",
  )
})

test("a centred content span sits in the middle of the available edge", () => {
  const resolved = barGeometryFor(
    "floating",
    "bottom",
    { width: 1000, height: 800 },
    MARGINS,
    contentMetrics(400),
  )
  // Available = 1000 - left(12) - right(12) = 976; slack = 576; half = 288.
  assert.equal(resolved.edgeRect.primary, 12 + 288)
  assert.equal(resolved.monitorRect.x, 300)
})

test("alignment places a content span at the start or the end", () => {
  const atStart = barGeometryFor(
    "floating",
    "bottom",
    { width: 1000, height: 800 },
    MARGINS,
    contentMetrics(400, "start"),
  )
  assert.equal(atStart.edgeRect.primary, 12)

  const atEnd = barGeometryFor(
    "floating",
    "bottom",
    { width: 1000, height: 800 },
    MARGINS,
    contentMetrics(400, "end"),
  )
  assert.equal(atEnd.edgeRect.primary, 12 + 576)
})

test("a content span wider than the edge is clamped, not overflowed", () => {
  const resolved = barGeometryFor(
    "floating",
    "bottom",
    { width: 1000, height: 800 },
    MARGINS,
    contentMetrics(9000),
  )
  assert.equal(resolved.edgeRect.span, 976)
  assert.equal(resolved.edgeRect.primary, 12, "a clamped span has no slack")
})

test("a surface with nothing to show has no geometry", () => {
  for (const extent of [0, -10, Number.NaN]) {
    const resolution = resolveBarGeometry(
      "floating",
      "bottom",
      { width: 1000, height: 800 },
      MARGINS,
      contentMetrics(extent),
    )
    assert.equal(resolution.state, "unavailable", `extent ${extent}`)
    assert.equal(resolution.reason, "empty-content-span")
  }
})

test("attaching overrides a content span and fills the edge", () => {
  // This is the behaviour that lets a Dock dock: content-sized while floating,
  // full-width and square once the workspace is maximized.
  const floating = barGeometryFor(
    "floating",
    "bottom",
    { width: 1000, height: 800 },
    MARGINS,
    contentMetrics(400),
  )
  const attached = barGeometryFor(
    "attached",
    "bottom",
    { width: 1000, height: 800 },
    MARGINS,
    contentMetrics(400),
  )

  assert.equal(floating.edgeRect.span, 400)
  assert.equal(attached.edgeRect.span, 1000, "attached spans the whole monitor")
  assert.equal(attached.edgeRect.primary, 0, "attached starts at the edge")
  assert.equal(cornersAreUniform(attached.corners), true)
  assert.equal(attached.corners.topLeft, 0, "attached is square")
})

test("thickness comes from the metrics rather than the panel constant", () => {
  const resolved = barGeometryFor(
    "floating",
    "bottom",
    { width: 1000, height: 800 },
    MARGINS,
    contentMetrics(400, "center", 72),
  )
  assert.equal(resolved.thickness, 72)
  assert.equal(resolved.edgeRect.thickness, 72)
  assert.equal(resolved.monitorRect.height, 72)
  assert.equal(
    barReservedExtent(resolved),
    MARGINS.margins.bottom + 72 + MARGINS.margins.top,
  )
})

test("omitting metrics keeps the Dash Panel's own geometry", () => {
  const implicit = barGeometryFor(
    "floating",
    "top",
    { width: MONITOR_WIDTH, height: MONITOR_HEIGHT },
    MARGINS,
  )
  const explicit = barGeometryFor(
    "floating",
    "top",
    { width: MONITOR_WIDTH, height: MONITOR_HEIGHT },
    MARGINS,
    { thickness: DASH_PANEL_THICKNESS, span: { kind: "fill" } },
  )
  assert.equal(barGeometryEquals(implicit, explicit), true)
})

test("roundness is measured against the content span, not the whole edge", () => {
  // A narrow surface cannot carry a radius wider than half of itself, even
  // though the edge it sits on is far wider.
  const resolution = resolveBarGeometry(
    "floating",
    "bottom",
    { width: 3440, height: 1440 },
    { margins: MARGINS.margins, roundness: 20 },
    contentMetrics(30),
  )
  assert.equal(resolution.state, "unavailable")
  assert.equal(resolution.reason, "roundness-exceeds-panel")
})

test("a vertical content span is measured down the edge", () => {
  const resolved = barGeometryFor(
    "floating",
    "left",
    { width: 1000, height: 800 },
    MARGINS,
    contentMetrics(300),
  )
  // Available = 800 - top(8) - bottom(8) = 784; slack = 484; half = 242.
  assert.equal(resolved.edgeRect.span, 300)
  assert.equal(resolved.monitorRect.height, 300)
  assert.equal(resolved.monitorRect.y, 8 + 242)
})
