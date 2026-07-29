import assert from "node:assert/strict"
import test from "node:test"

import {
  monitorTargetsEqual,
  resolveMonitorTarget,
} from "../src/dash/monitorTarget.ts"
import {
  createDashPanelInstanceIdentity,
} from "../src/dash/identity.ts"
import {
  reconcileMonitorOwnership,
} from "../src/surfaces/monitorOwnership.ts"

const primary = Object.freeze({ connector: "DP-2" })
const secondary = Object.freeze({ connector: "DP-4" })
const portrait = Object.freeze({ connector: "HDMI-A-2" })

function resolve(target, monitors) {
  return resolveMonitorTarget(
    target,
    monitors.map((value) => ({
      connector: value.connector,
      value,
    })),
  )
}

test("all mode resolves every connected monitor in monitor order", () => {
  const resolution = resolve(
    { mode: "all" },
    [secondary, primary, portrait],
  )

  assert.deepEqual(resolution.eligible, [secondary, primary, portrait])
  assert.deepEqual(
    resolution.resolvedConnectors,
    ["DP-2", "DP-4", "HDMI-A-2"],
  )
  assert.deepEqual(resolution.configuredConnectors, [])
  assert.deepEqual(resolution.unresolvedConnectors, [])
})

test("selected mode resolves exact connectors without falling back", () => {
  const resolution = resolve(
    { mode: "selected", connectors: ["DP-2", "HDMI-A-2"] },
    [secondary, primary],
  )

  assert.deepEqual(resolution.eligible, [primary])
  assert.deepEqual(resolution.configuredConnectors, ["DP-2", "HDMI-A-2"])
  assert.deepEqual(resolution.resolvedConnectors, ["DP-2"])
  assert.deepEqual(resolution.unresolvedConnectors, ["HDMI-A-2"])
  assert.equal(resolution.eligible.includes(secondary), false)
})

test("a disconnected selected connector produces no runtime fallback", () => {
  const resolution = resolve(
    { mode: "selected", connectors: ["HDMI-A-2"] },
    [primary, secondary],
  )

  assert.deepEqual(resolution.eligible, [])
  assert.deepEqual(resolution.resolvedConnectors, [])
  assert.deepEqual(resolution.unresolvedConnectors, ["HDMI-A-2"])
})

test("monitor order does not change connector-based identities", () => {
  const target = {
    mode: "selected",
    connectors: ["DP-2", "HDMI-A-2"],
  }
  const first = resolve(target, [portrait, primary])
  const second = resolve(target, [primary, portrait])
  const identities = (resolution) =>
    resolution.eligible
      .map(({ connector }) =>
        createDashPanelInstanceIdentity("dash1", connector).instanceId
      )
      .sort()

  assert.deepEqual(identities(first), identities(second))
  assert.deepEqual(identities(first), ["dash1@DP-2", "dash1@HDMI-A-2"])
})

test("target equality compares normalized target intent", () => {
  assert.equal(monitorTargetsEqual({ mode: "all" }, { mode: "all" }), true)
  assert.equal(
    monitorTargetsEqual(
      { mode: "selected", connectors: ["DP-2"] },
      { mode: "selected", connectors: ["DP-2"] },
    ),
    true,
  )
  assert.equal(
    monitorTargetsEqual(
      { mode: "selected", connectors: ["DP-2"] },
      { mode: "selected", connectors: ["DP-4"] },
    ),
    false,
  )
})

test("all to selected retires only the excluded monitor", () => {
  const selected = resolve(
    { mode: "selected", connectors: ["DP-2", "DP-4"] },
    [primary, secondary, portrait],
  )
  const changes = reconcileMonitorOwnership(
    new Set([primary, secondary, portrait]),
    selected.eligible,
  )

  assert.deepEqual(changes.retained, [primary, secondary])
  assert.deepEqual(changes.removed, [portrait])
  assert.deepEqual(changes.added, [])
})

test("selected expansion creates only newly eligible monitors", () => {
  const expanded = resolve(
    { mode: "selected", connectors: ["DP-2", "DP-4"] },
    [primary, secondary, portrait],
  )
  const changes = reconcileMonitorOwnership(
    new Set([primary]),
    expanded.eligible,
  )

  assert.deepEqual(changes.retained, [primary])
  assert.deepEqual(changes.added, [secondary])
  assert.deepEqual(changes.removed, [])
})

test("unchanged targeting creates no ownership churn", () => {
  const resolution = resolve(
    { mode: "selected", connectors: ["DP-2", "DP-4"] },
    [secondary, primary],
  )
  const changes = reconcileMonitorOwnership(
    new Set([primary, secondary]),
    resolution.eligible,
  )

  assert.deepEqual(changes.added, [])
  assert.deepEqual(changes.removed, [])
  assert.deepEqual(new Set(changes.retained), new Set([primary, secondary]))
})

test("disconnect and reconnect preserve the connector-derived identity", () => {
  const before = createDashPanelInstanceIdentity("dash1", "DP-2")
  const disconnected = resolve(
    { mode: "selected", connectors: ["DP-2"] },
    [],
  )
  const reconnected = resolve(
    { mode: "selected", connectors: ["DP-2"] },
    [{ connector: "DP-2" }],
  )
  const after = createDashPanelInstanceIdentity(
    "dash1",
    reconnected.eligible[0].connector,
  )

  assert.deepEqual(disconnected.unresolvedConnectors, ["DP-2"])
  assert.equal(before.instanceId, after.instanceId)
  assert.equal(before.targetId, after.targetId)
})
