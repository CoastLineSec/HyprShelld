import assert from "node:assert/strict"
import test from "node:test"

import {
  createFoundationTargetIdentity,
  foundationGlassTarget,
} from "../src/surfaces/targetIdentity.ts"

test("uses one deterministic namespace source for surface and plugin identity", () => {
  const identity = createFoundationTargetIdentity("DP-1")
  assert.deepEqual(identity, {
    surfaceId: "DP-1",
    namespace: "hgs:foundation:DP-1",
    targetId: "foundation-DP-1",
  })
  assert.equal(foundationGlassTarget(identity).selector.namespace, identity.namespace)
})

test("different allocated surface ids cannot produce duplicate identities", () => {
  const identities = ["DP-1", "DP-1-2", "HDMI-A-1"].map(
    createFoundationTargetIdentity,
  )
  assert.equal(new Set(identities.map(({ namespace }) => namespace)).size, 3)
  assert.equal(new Set(identities.map(({ targetId }) => targetId)).size, 3)
})

test("rejects empty or namespace-unsafe surface ids", () => {
  assert.throws(() => createFoundationTargetIdentity(""), /Invalid/)
  assert.throws(() => createFoundationTargetIdentity("DP 1"), /Invalid/)
})
