import assert from "node:assert/strict"
import test from "node:test"

import {
  BAR_CONTENT_HEIGHT,
  BAR_CORNER_RADIUS,
  barGeometryEquals,
  barGeometryFor,
  barReservedHeight,
  cornersAreUniform,
} from "../src/bar/geometry.ts"
import {
  affectsAttachment,
  resolveMonitorAttachment,
} from "../src/services/hyprland/monitorAttachment.ts"

const MONITOR_WIDTH = 3440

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
  const geometry = barGeometryFor("floating", MONITOR_WIDTH)
  assert.deepEqual(geometry.margins, {
    top: 8,
    right: 12,
    bottom: 8,
    left: 12,
  })
  assert.deepEqual(geometry.rect, {
    x: 12,
    y: 8,
    width: MONITOR_WIDTH - 24,
    height: BAR_CONTENT_HEIGHT,
  })
})

test("attached geometry is one full-width rectangle with no margin", () => {
  const geometry = barGeometryFor("attached", MONITOR_WIDTH)
  assert.deepEqual(geometry.margins, {
    top: 0,
    right: 0,
    bottom: 0,
    left: 0,
  })
  assert.deepEqual(geometry.rect, {
    x: 0,
    y: 0,
    width: MONITOR_WIDTH,
    height: BAR_CONTENT_HEIGHT,
  })
})

test("per-corner radii follow the attachment state", () => {
  assert.deepEqual(barGeometryFor("floating", MONITOR_WIDTH).corners, {
    topLeft: BAR_CORNER_RADIUS,
    topRight: BAR_CORNER_RADIUS,
    bottomRight: BAR_CORNER_RADIUS,
    bottomLeft: BAR_CORNER_RADIUS,
  })
})

test("attached geometry has four zero corner radii", () => {
  const corners = barGeometryFor("attached", MONITOR_WIDTH).corners
  assert.equal(corners.topLeft, 0)
  assert.equal(corners.topRight, 0)
  assert.equal(corners.bottomRight, 0)
  assert.equal(corners.bottomLeft, 0)
})

test("uniform corners are recognized so the glass can stay a rounded rect", () => {
  assert.equal(
    cornersAreUniform(barGeometryFor("floating", MONITOR_WIDTH).corners),
    true,
  )
  assert.equal(
    cornersAreUniform(barGeometryFor("attached", MONITOR_WIDTH).corners),
    true,
  )
})

test("attached state reserves exactly the bar so a window sits flush beneath it", () => {
  const floating = barGeometryFor("floating", MONITOR_WIDTH)
  const attached = barGeometryFor("attached", MONITOR_WIDTH)
  assert.equal(barReservedHeight(floating), 8 + BAR_CONTENT_HEIGHT + 8)
  assert.equal(barReservedHeight(attached), BAR_CONTENT_HEIGHT)
})

test("the reserved zone always ends where the bar ends", () => {
  // No hidden gap: whatever the state, the bottom of the reserved zone is the
  // bottom of the surface the bar draws.
  for (const attachment of ["floating", "attached"]) {
    const geometry = barGeometryFor(attachment, MONITOR_WIDTH)
    assert.equal(
      barReservedHeight(geometry),
      geometry.rect.y + geometry.rect.height + geometry.margins.bottom,
    )
  }
})

test("a monitor too narrow for the margins publishes no geometry", () => {
  assert.equal(barGeometryFor("floating", 24), null)
  assert.equal(barGeometryFor("floating", 0), null)
  assert.equal(barGeometryFor("floating", Number.NaN), null)
  // Attached has no horizontal margin, so the same width still resolves.
  assert.equal(barGeometryFor("attached", 24)?.rect.width, 24)
})

test("resolved geometry equality suppresses only true no-op updates", () => {
  assert.equal(
    barGeometryEquals(
      barGeometryFor("floating", MONITOR_WIDTH),
      barGeometryFor("floating", MONITOR_WIDTH),
    ),
    true,
  )
  assert.equal(
    barGeometryEquals(
      barGeometryFor("floating", MONITOR_WIDTH),
      barGeometryFor("attached", MONITOR_WIDTH),
    ),
    false,
  )
  assert.equal(
    barGeometryEquals(
      barGeometryFor("floating", MONITOR_WIDTH),
      barGeometryFor("floating", MONITOR_WIDTH - 1),
    ),
    false,
  )
  assert.equal(barGeometryEquals(null, null), true)
  assert.equal(
    barGeometryEquals(null, barGeometryFor("floating", MONITOR_WIDTH)),
    false,
  )
})
