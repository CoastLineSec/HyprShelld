import assert from "node:assert/strict"
import test from "node:test"

import {
  SHELL_SURFACE_KINDS,
  createShellSurfaceInstanceIdentity,
  isShellSurfaceId,
  shellSurfaceIdPattern,
} from "../src/surfaces/surfaceIdentity.ts"
import { createDashPanelInstanceIdentity } from "../src/dash/identity.ts"

test("the Dash Panel's wire names did not move when identity became generic", () => {
  // `namespace` is what layer rules match and what Fluid Glass selects on;
  // `targetId` is what the plugin reports readiness for. A change to either
  // would break hand-written rules and silently stop glass resolving. The
  // nested runtime asserts this exact namespace.
  const identity = createDashPanelInstanceIdentity("dash1", "WAYLAND-1")
  assert.equal(identity.namespace, "hyprshelld:dash:dash1:WAYLAND-1")
  assert.equal(identity.targetId, "dash-dash1-WAYLAND-1")
  assert.equal(identity.instanceId, "dash1@WAYLAND-1")
  assert.equal(identity.surfaceId, "dash1-WAYLAND-1")
})

test("a dock resolves through the same rules with its own kind", () => {
  const identity = createShellSurfaceInstanceIdentity("dock", "dock1", "DP-2")
  assert.deepEqual(identity, {
    kind: "dock",
    definitionId: "dock1",
    outputId: "DP-2",
    instanceId: "dock1@DP-2",
    surfaceId: "dock1-DP-2",
    namespace: "hyprshelld:dock:dock1:DP-2",
    targetId: "dock-dock1-DP-2",
  })
})

test("every kind produces a distinct namespace for the same output", () => {
  const namespaces = SHELL_SURFACE_KINDS.map(
    (kind) =>
      createShellSurfaceInstanceIdentity(kind, `${kind}1`, "DP-2").namespace,
  )
  assert.equal(new Set(namespaces).size, SHELL_SURFACE_KINDS.length)
  assert.deepEqual(namespaces, [
    "hyprshelld:dash:dash1:DP-2",
    "hyprshelld:dock:dock1:DP-2",
    "hyprshelld:frame:frame1:DP-2",
  ])
})

test("ids are the kind followed by a one-based ordinal", () => {
  for (const id of ["dock1", "dock2", "dock999"]) {
    assert.equal(isShellSurfaceId("dock", id), true, id)
  }
  for (const id of ["dock0", "dock01", "dock", "Dock1", "dash1", 1, null]) {
    assert.equal(isShellSurfaceId("dock", id), false, String(id))
  }
})

test("an id belonging to another kind is rejected", () => {
  // Guards against a dock definition being handed a panel id and quietly
  // claiming the panel's namespace.
  assert.throws(
    () => createShellSurfaceInstanceIdentity("dock", "dash1", "DP-2"),
    /Invalid dock surface id/,
  )
  assert.throws(
    () => createShellSurfaceInstanceIdentity("dash", "dock1", "DP-2"),
    /Invalid dash surface id/,
  )
})

test("output ids that could break a namespace are rejected", () => {
  for (const output of ["", "DP 2", "DP:2", "DP/2"]) {
    assert.throws(
      () => createShellSurfaceInstanceIdentity("dock", "dock1", output),
      /Invalid dock surface output id/,
      JSON.stringify(output),
    )
  }
})

test("the id pattern is per kind", () => {
  assert.equal(shellSurfaceIdPattern("dash").source, "^dash[1-9][0-9]*$")
  assert.equal(shellSurfaceIdPattern("dock").source, "^dock[1-9][0-9]*$")
})

test("identity is deterministic", () => {
  assert.deepEqual(
    createShellSurfaceInstanceIdentity("dock", "dock2", "HDMI-A-1"),
    createShellSurfaceInstanceIdentity("dock", "dock2", "HDMI-A-1"),
  )
})
