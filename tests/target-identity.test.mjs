import assert from "node:assert/strict"
import test from "node:test"

import { barGeometryFor } from "../src/bar/geometry.ts"
import {
  barGlassTarget,
  createBarTargetIdentity,
} from "../src/surfaces/targetIdentity.ts"

test("uses one deterministic namespace source for surface and plugin identity", () => {
  const identity = createBarTargetIdentity("DP-1")
  assert.deepEqual(identity, {
    surfaceId: "DP-1",
    namespace: "hgs:bar:DP-1",
    targetId: "bar-DP-1",
  })
  const target = barGlassTarget(identity, barGeometryFor("floating", 1024))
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

test("attached bars publish the exact compound geometry accepted by v2", () => {
  const identity = createBarTargetIdentity("DP-1")
  const target = barGlassTarget(identity, barGeometryFor("attached", 3440))
  assert.deepEqual(target.geometry, {
    space: "surface-local",
    x: 0,
    y: 0,
    width: 3440,
    height: 44,
  })
  assert.deepEqual(target.shape, {
    kind: "compound",
    base: {
      corner_radii: {
        top_left: 0,
        top_right: 0,
        bottom_right: 18,
        bottom_left: 18,
      },
    },
  })
})

test("different allocated surface ids cannot produce duplicate identities", () => {
  const identities = ["DP-1", "DP-1-2", "HDMI-A-1"].map(
    createBarTargetIdentity,
  )
  assert.equal(new Set(identities.map(({ namespace }) => namespace)).size, 3)
  assert.equal(new Set(identities.map(({ targetId }) => targetId)).size, 3)
})

test("rejects empty or namespace-unsafe surface ids", () => {
  assert.throws(() => createBarTargetIdentity(""), /Invalid/)
  assert.throws(() => createBarTargetIdentity("DP 1"), /Invalid/)
})
