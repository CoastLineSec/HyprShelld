import assert from "node:assert/strict"
import test from "node:test"

import {
  LatestVisibilityCoordinator,
  outwardTravel,
  visibilityFrame,
  visibleState,
} from "../src/bar/visibility.ts"

const monitor = { width: 1920, height: 1080 }

test("hide travel exits outward through every configured edge", () => {
  assert.equal(
    outwardTravel("top", monitor, {
      x: 12, y: 8, width: 1896, height: 44,
    }),
    52,
  )
  assert.equal(
    outwardTravel("bottom", monitor, {
      x: 12, y: 1028, width: 1896, height: 44,
    }),
    52,
  )
  assert.equal(
    outwardTravel("left", monitor, {
      x: 12, y: 8, width: 44, height: 1064,
    }),
    56,
  )
  assert.equal(
    outwardTravel("right", monitor, {
      x: 1864, y: 8, width: 44, height: 1064,
    }),
    56,
  )
})

test("accepted compositor timing controls visibility endpoints", () => {
  /** @type {import("../src/services/fluidglass/types.ts").FluidGlassVisibilityTransition} */
  const transition = {
    targetId: "dash1.target.DP-2",
    transitionId: "hide-1",
    sourceGeneration: 4,
    successorGeneration: 5,
    direction: "hide",
    state: "active",
    anchorMs: 1_000,
    durationMs: 200,
    easing: "ease-out-cubic",
    activation: "first-successful-draw",
    startingProgress: 0,
    sourceOffset: { x: 0, y: 0 },
    destinationOffset: { x: 0, y: -52 },
    sourceOpacity: 1,
    destinationOpacity: 0,
    output: "DP-2",
    outputGeneration: 9,
    detail: "active",
  }
  assert.deepEqual(visibilityFrame(transition, 1_000), {
    offset: { x: 0, y: 0 },
    opacity: 1,
    progress: 0,
    complete: false,
  })
  const end = visibilityFrame(transition, 1_200)
  assert.deepEqual(end.offset, { x: 0, y: -52 })
  assert.equal(end.opacity, 0)
  assert.equal(end.complete, true)
})

test("reversal begins from the accepted current presentation", () => {
  /** @type {import("../src/services/fluidglass/types.ts").FluidGlassVisibilityTransition} */
  const reverse = {
    targetId: "dash1.target.DP-2",
    transitionId: "reveal-2",
    sourceGeneration: 5,
    successorGeneration: 6,
    direction: "reveal",
    state: "active",
    anchorMs: 1_080,
    durationMs: 200,
    easing: "ease-out-cubic",
    activation: "first-successful-draw",
    startingProgress: 0,
    sourceOffset: { x: 0, y: -31 },
    destinationOffset: { x: 0, y: 0 },
    sourceOpacity: 0.4,
    destinationOpacity: 1,
    output: "DP-2",
    outputGeneration: 9,
    detail: "superseded",
  }
  const first = visibilityFrame(reverse, 1_080)
  assert.deepEqual(first.offset, reverse.sourceOffset)
  assert.equal(first.opacity, reverse.sourceOpacity)
})

test("settled semantic states remain separate from fullscreen visibility", () => {
  assert.equal(visibleState("floating"), "visible-floating")
  assert.equal(visibleState("attached"), "visible-attached")
})

test("rapid visibility requests serialize and apply only the latest queued state", async () => {
  let releaseFirst = /** @type {(value?: unknown) => void} */ (() => {})
  const first = new Promise((resolve) => {
    releaseFirst = resolve
  })
  const started = []
  const revisions = []
  const coordinator = new LatestVisibilityCoordinator(
    async (state, revision) => {
      started.push(state)
      if (started.length === 1) await first
      revisions.push(revision)
    },
  )

  assert.equal(coordinator.request("fullscreen"), 1)
  assert.equal(coordinator.request("normal"), 2)
  assert.equal(coordinator.request("fullscreen"), 3)
  assert.equal(coordinator.request("normal"), 4)
  releaseFirst()
  await coordinator.whenIdle()

  assert.deepEqual(started, ["fullscreen", "normal"])
  assert.deepEqual(revisions, [1, 4])
})

test("supersession invalidates active work before the next apply", async () => {
  let releaseFirst = /** @type {(value?: unknown) => void} */ (() => {})
  const first = new Promise((resolve) => {
    releaseFirst = resolve
  })
  const superseded = []
  const coordinator = new LatestVisibilityCoordinator(
    async (_state, revision) => {
      if (revision === 1) await first
    },
    (revision) => superseded.push(revision),
  )

  coordinator.request("fullscreen")
  coordinator.request("normal")
  assert.deepEqual(superseded, [1, 2])
  releaseFirst()
  await coordinator.whenIdle()
})
