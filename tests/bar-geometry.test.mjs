import assert from "node:assert/strict"
import test from "node:test"

import {
  BAR_CONTENT_HEIGHT,
  barGeometryEquals,
  barGeometryFor,
  barReservedHeight,
  cornersAreUniform,
  resolveBarGeometry,
} from "../src/bar/geometry.ts"
import {
  DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
} from "../src/dash/types.ts"
import {
  affectsAttachment,
  resolveMonitorAttachment,
} from "../src/services/hyprland/monitorAttachment.ts"

const MONITOR_WIDTH = 3440
const MONITOR_HEIGHT = 1440

function geometry(
  attachment,
  width = MONITOR_WIDTH,
  height = MONITOR_HEIGHT,
  floating = DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
) {
  return barGeometryFor(attachment, { width, height }, floating)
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
  assert.deepEqual(value.rect, {
    x: 12,
    y: 8,
    width: MONITOR_WIDTH - 24,
    height: BAR_CONTENT_HEIGHT,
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
  assert.deepEqual(value.rect, {
    x: 0,
    y: 0,
    width: MONITOR_WIDTH,
    height: BAR_CONTENT_HEIGHT,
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
  assert.equal(barReservedHeight(floating), 8 + BAR_CONTENT_HEIGHT + 8)
  assert.equal(barReservedHeight(attached), BAR_CONTENT_HEIGHT)
})

test("the reserved zone always ends where the bar ends", () => {
  // No hidden gap: whatever the state, the bottom of the reserved zone is the
  // bottom of the surface the bar draws.
  for (const attachment of ["floating", "attached"]) {
    const value = geometry(attachment)
    assert.equal(
      barReservedHeight(value),
      value.rect.y + value.rect.height + value.margins.bottom,
    )
  }
})

test("a monitor too narrow for the margins publishes no geometry", () => {
  assert.equal(geometry("floating", 24), null)
  assert.equal(geometry("floating", 0), null)
  assert.equal(geometry("floating", Number.NaN), null)
  // Attached has no horizontal margin, so the same width still resolves.
  assert.equal(geometry("attached", 24)?.rect.width, 24)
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
  assert.deepEqual(symmetric.rect, {
    x: 20,
    y: 16,
    width: 2520,
    height: 44,
  })
  assert.equal(barReservedHeight(symmetric), 76)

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
  assert.deepEqual(asymmetric.rect, {
    x: 7,
    y: 3,
    width: 1892,
    height: 44,
  })
  assert.equal(barReservedHeight(asymmetric), 56)
})

test("zero margins and zero roundness remain a valid floating intent", () => {
  const value = geometry("floating", 800, 600, {
    margins: { top: 0, right: 0, bottom: 0, left: 0 },
    roundness: 0,
  })
  assert.deepEqual(value.rect, { x: 0, y: 0, width: 800, height: 44 })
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
    resolveBarGeometry("floating", { width: 24, height: 1080 }, floating),
    {
      state: "unavailable",
      reason: "horizontal-margins-exceed-monitor",
      geometry: null,
    },
  )
  assert.equal(
    resolveBarGeometry(
      "floating",
      { width: 1080, height: 59 },
      floating,
    ).reason,
    "vertical-margins-exceed-monitor",
  )
  assert.equal(
    resolveBarGeometry(
      "floating",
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
  assert.equal(geometry("floating", 3440, 1440, floating).rect.width, 3418)
  assert.equal(geometry("floating", 1080, 1920, floating).rect.width, 1058)
})

test("attached geometry ignores floating customization", () => {
  const attached = geometry("attached", 3440, 1440, {
    margins: { top: 100, right: 200, bottom: 300, left: 400 },
    roundness: 22,
  })
  assert.deepEqual(attached.rect, {
    x: 0,
    y: 0,
    width: 3440,
    height: 44,
  })
  assert.equal(barReservedHeight(attached), 44)
  assert.deepEqual(new Set(Object.values(attached.corners)), new Set([0]))
})
