import assert from "node:assert/strict"
import test from "node:test"

import {
  reconcileMonitorOwnership,
} from "../src/surfaces/monitorOwnership.ts"

test("monitor addition and removal affect only the changed ownership", () => {
  const first = { connector: "DP-1" }
  const second = { connector: "HDMI-A-1" }
  const added = { connector: "DP-2" }
  const result = reconcileMonitorOwnership(
    new Set([first, second]),
    [second, added],
  )
  assert.deepEqual(result.added, [added])
  assert.deepEqual(result.retained, [second])
  assert.deepEqual(result.removed, [first])
})

test("same-connector object replacement is a new surface lifetime", () => {
  const retired = { connector: "DP-1" }
  const replacement = { connector: "DP-1" }
  const result = reconcileMonitorOwnership(
    new Set([retired]),
    [replacement],
  )
  assert.deepEqual(result.removed, [retired])
  assert.deepEqual(result.added, [replacement])
  assert.deepEqual(result.retained, [])
})

test("duplicate current object references do not create duplicate additions", () => {
  const monitor = { connector: "DP-1" }
  const result = reconcileMonitorOwnership(new Set(), [monitor, monitor])
  assert.deepEqual(result.added, [monitor])
})
