import assert from "node:assert/strict"
import test from "node:test"

import {
  panelFluidGlassEligible,
  resolveReadyGlassTargets,
  resolvePanelFluidGlassPolicy,
} from "../src/surfaces/fluidGlassPolicy.ts"

/** @returns {import("../src/services/fluidglass/types.ts").FluidGlassStatus} */
function runtime(overrides = {}) {
  return {
    configured: true,
    transportActive: true,
    pluginAvailable: true,
    protocolCompatible: true,
    drawingOutputs: ["DP-1"],
    drawingTargets: ["dash-dash1-DP-1"],
    targetLiveness: true,
    rendererReady: true,
    eventConnection: "connected",
    phase: "session-active",
    desiredTargets: 1,
    activeGeneration: 2,
    lastSynchronization: "liveness-confirmed",
    compositorInstance: "nested",
    lastError: null,
    ...overrides,
  }
}

test("same-output panel readiness remains independent", () => {
  const candidates = [
    { targetId: "dash1", output: "DP-1", eligible: true },
    { targetId: "dash2", output: "DP-1", eligible: true },
  ]
  const ready = resolveReadyGlassTargets(candidates, {
    drawingTargets: ["dash1"],
    drawingOutputs: ["DP-1"],
    exactTargets: true,
  })
  assert.deepEqual([...ready], ["dash1"])
})

test("older output-only liveness fails closed with two panels", () => {
  const candidates = [
    { targetId: "dash1", output: "DP-1", eligible: true },
    { targetId: "dash2", output: "DP-1", eligible: true },
  ]
  const ambiguous = resolveReadyGlassTargets(candidates, {
    drawingTargets: [],
    drawingOutputs: ["DP-1"],
    exactTargets: false,
  })
  assert.deepEqual([...ambiguous], [])

  const single = resolveReadyGlassTargets([candidates[0]], {
    drawingTargets: [],
    drawingOutputs: ["DP-1"],
    exactTargets: false,
  })
  assert.deepEqual([...single], ["dash1"])
})

function policy({
  panelEnabled = true,
  globalEnabled = true,
  geometryAvailable = true,
  presented = false,
  runtimeStatus = runtime(),
} = {}) {
  return resolvePanelFluidGlassPolicy({
    panel: { fluidGlassEnabled: panelEnabled },
    globalEnabled,
    runtime: runtimeStatus,
    targetId: "dash-dash1-DP-1",
    geometryAvailable,
    presented,
  })
}

for (const [globalEnabled, panelEnabled, eligible] of [
  [true, true, true],
  [true, false, false],
  [false, true, false],
  [false, false, false],
]) {
  test(`global ${globalEnabled} and panel ${panelEnabled} resolve eligibility`, () => {
    assert.equal(
      panelFluidGlassEligible(
        { fluidGlassEnabled: panelEnabled },
        globalEnabled,
      ),
      eligible,
    )
  })
}

test("a disabled panel always selects complete neutral presentation", () => {
  assert.deepEqual(policy({ panelEnabled: false, presented: true }), {
    panelEnabled: false,
    globalEnabled: true,
    eligible: false,
    targetPublished: false,
    targetId: null,
    pluginAvailable: true,
    protocolCompatible: true,
    rendererReady: true,
    mode: "neutral",
    reason: "panel-disabled",
  })
})

test("panel enablement cannot bypass the global master", () => {
  const result = policy({ globalEnabled: false, presented: true })
  assert.equal(result.eligible, false)
  assert.equal(result.targetPublished, false)
  assert.equal(result.targetId, null)
  assert.equal(result.mode, "neutral")
  assert.equal(result.reason, "global-disabled")
})

test("plugin loss and incompatibility remain safe fallback states", () => {
  const unavailable = policy({
    runtimeStatus: runtime({
      transportActive: true,
      pluginAvailable: false,
      protocolCompatible: false,
      rendererReady: false,
      phase: "plugin-unavailable",
    }),
  })
  assert.equal(unavailable.mode, "fallback")
  assert.equal(unavailable.reason, "plugin-unavailable")
  assert.equal(unavailable.targetPublished, true)

  const incompatible = policy({
    runtimeStatus: runtime({
      protocolCompatible: false,
      rendererReady: false,
      phase: "plugin-incompatible",
    }),
  })
  assert.equal(incompatible.mode, "fallback")
  assert.equal(incompatible.reason, "plugin-incompatible")
})

test("renderer readiness and exact draw acknowledgement are distinct", () => {
  const rendererUnavailable = policy({
    runtimeStatus: runtime({
      rendererReady: false,
      phase: "renderer-not-ready",
    }),
  })
  assert.equal(rendererUnavailable.mode, "fallback")
  assert.equal(rendererUnavailable.reason, "renderer-not-ready")

  const waiting = policy()
  assert.equal(waiting.mode, "waiting-for-drawn")
  assert.equal(waiting.reason, "waiting-for-drawn")

  const drawn = policy({ presented: true })
  assert.equal(drawn.mode, "glass")
  assert.equal(drawn.reason, "drawn")
})

test("unavailable geometry never publishes a target", () => {
  const result = policy({ geometryAvailable: false })
  assert.equal(result.eligible, true)
  assert.equal(result.targetPublished, false)
  assert.equal(result.targetId, null)
  assert.equal(result.mode, "neutral")
  assert.equal(result.reason, "geometry-unavailable")
})
