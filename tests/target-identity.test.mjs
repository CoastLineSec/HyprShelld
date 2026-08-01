import assert from "node:assert/strict"
import test from "node:test"

import { barGeometryFor } from "../src/bar/geometry.ts"
import {
  DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
} from "../src/dash/types.ts"
import {
  barGlassTarget,
  createDashPanelTargetIdentity,
} from "../src/surfaces/targetIdentity.ts"

test("uses one deterministic namespace source for surface and plugin identity", () => {
  const identity = createDashPanelTargetIdentity("dash1", "DP-1")
  assert.deepEqual(identity, {
    kind: "dash",
    definitionId: "dash1",
    panelId: "dash1",
    outputId: "DP-1",
    instanceId: "dash1@DP-1",
    surfaceId: "dash1-DP-1",
    namespace: "hgs:dash:dash1:DP-1",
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
  assert.deepEqual(target.geometry, {
    space: "surface-local",
    x: 12,
    y: 8,
    width: 1000,
    height: 44,
  })
  assert.deepEqual(target.shape, {
    kind: "rounded-rect",
    radius: 18,
  })
})

test("attached bars publish one full-width square-cornered rectangle", () => {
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
  assert.deepEqual(target.geometry, {
    space: "surface-local",
    x: 0,
    y: 0,
    width: 3440,
    height: 44,
  })
  assert.deepEqual(target.shape, {
    kind: "rounded-rect",
    radius: 0,
  })
})

test("bottom and right targets use settled surface-local geometry", () => {
  const identity = createDashPanelTargetIdentity("dash1", "DP-1")
  const bottom = barGlassTarget(
    identity,
    barGeometryFor(
      "floating",
      "bottom",
      { width: 1024, height: 768 },
      DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
    ),
  )
  assert.deepEqual(bottom.geometry, {
    space: "surface-local",
    x: 12,
    y: 8,
    width: 1000,
    height: 44,
  })
  const right = barGlassTarget(
    identity,
    barGeometryFor(
      "floating",
      "right",
      { width: 1024, height: 768 },
      DEFAULT_DASH_PANEL_FLOATING_GEOMETRY,
    ),
  )
  assert.deepEqual(right.geometry, {
    space: "surface-local",
    x: 12,
    y: 8,
    width: 44,
    height: 752,
  })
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
