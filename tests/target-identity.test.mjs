import assert from "node:assert/strict"
import { readdir, readFile } from "node:fs/promises"
import test from "node:test"

import { resolveBarGeometry } from "../src/bar/geometry.ts"
import {
  DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
} from "../src/dash/types.ts"
import {
  barGlassTarget,
  createDashPanelTargetIdentity,
} from "../src/surfaces/targetIdentity.ts"

function barGeometryFor(...args) {
  return resolveBarGeometry(...args).geometry
}

test("uses one deterministic namespace source for surface and plugin identity", () => {
  const identity = createDashPanelTargetIdentity("dash1", "DP-1")
  assert.deepEqual(identity, {
    kind: "dash",
    definitionId: "dash1",
    panelId: "dash1",
    outputId: "DP-1",
    instanceId: "dash1@DP-1",
    surfaceId: "dash1-DP-1",
    namespace: "hyprshelld:dash:dash1:DP-1",
    targetId: "dash-dash1-DP-1",
  })
  const target = barGlassTarget(
    identity,
    barGeometryFor(
      "floating",
      "top",
      { width: 1024, height: 768 },
      DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
    ),
  )
  assert.equal(target.selector.namespace, identity.namespace)
  // Geometry is deliberately absent: the compositor reads the surface's own
  // live position and the panel's input region, so there is one source of
  // truth. Publishing it as well is what let the two disagree.
  assert.equal(target.geometry, undefined)
  assert.deepEqual(target.shape, {
    kind: "rounded-rect",
    radius: 18,
  })
})

test("an attached bar publishes square corners and no geometry", () => {
  // Attachment changes the shape the compositor must draw, which it cannot read
  // from a layer surface, so the shape still crosses. Where the panel is does
  // not: the surface itself already moved, and Hyprland animated the move.
  const identity = createDashPanelTargetIdentity("dash1", "DP-1")
  const target = barGlassTarget(
    identity,
    barGeometryFor(
      "attached",
      "top",
      { width: 3440, height: 1440 },
      DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
    ),
  )
  assert.equal(target.geometry, undefined)
  assert.deepEqual(target.shape, { kind: "rounded-rect", radius: 0 })
})

test("every edge publishes shape without geometry", () => {
  // The visible rectangle differs per edge, and none of it crosses any more.
  const identity = createDashPanelTargetIdentity("dash1", "DP-1")
  for (const edge of ["top", "bottom", "left", "right"]) {
    const target = barGlassTarget(
      identity,
      barGeometryFor(
        "floating",
        edge,
        { width: 1024, height: 768 },
        DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
      ),
    )
    assert.equal(target.geometry, undefined, `${edge} still publishes geometry`)
    assert.deepEqual(
      target.shape,
      { kind: "rounded-rect", radius: 18 },
      `${edge} lost its shape`,
    )
    assert.equal(target.selector.namespace, identity.namespace)
  }
})

test("different allocated surface ids cannot produce duplicate identities", () => {
  const identities = ["DP-1", "DP-1-2", "HDMI-A-1"].map(
    (outputId) => createDashPanelTargetIdentity("dash1", outputId),
  )
  assert.equal(new Set(identities.map(({ namespace }) => namespace)).size, 3)
  assert.equal(new Set(identities.map(({ targetId }) => targetId)).size, 3)
})

test("rejects empty or namespace-unsafe surface ids", () => {
  assert.throws(
    () => createDashPanelTargetIdentity("dash1", ""),
    /Invalid/,
  )
  assert.throws(
    () => createDashPanelTargetIdentity("dash1", "DP 1"),
    /Invalid/,
  )
})

test("panel identity remains stable when its display name changes", () => {
  const before = createDashPanelTargetIdentity("dash2", "DP-1")
  const after = createDashPanelTargetIdentity("dash2", "DP-1")
  assert.deepEqual(after, before)
  assert.equal(before.instanceId, "dash2@DP-1")
})

test("rejects malformed stable panel ids", () => {
  for (const id of ["", "dash0", "dash01", "panel1", "dash 1"]) {
    assert.throws(
      () => createDashPanelTargetIdentity(id, "DP-1"),
      /Invalid/,
    )
  }
})

test("tests never use a retired fake target identity", async () => {
  // Readiness bugs hid for months because unit fixtures used identities the
  // shell cannot produce (a bar-flavored namespace and target-id prefix from
  // before the dash rename), which made namespace-derivation checks vacuously
  // pass. Production identity is "hyprshelld:dash:<panel>:<out>" /
  // "dash-<panel>-<out>" — every fixture uses it. The forbidden patterns are
  // assembled from pieces so this guard does not match itself.
  const forbidden = [
    "hyprshelld:" + "bar",
    '"' + "bar" + "-",
    "'" + "bar" + "-",
    "dash1" + ".target.",
  ]
  const testsDir = new URL("./", import.meta.url)
  const files = (await readdir(testsDir, { recursive: true }))
    .filter((name) => name.endsWith(".mjs"))
  assert.ok(files.length > 30, "the tests directory should be enumerable")
  for (const name of files) {
    const content = await readFile(new URL(name, testsDir), "utf8")
    for (const pattern of forbidden) {
      assert.equal(
        content.includes(pattern),
        false,
        `${name} uses the retired fake identity scheme "${pattern}"`,
      )
    }
  }
})
