import assert from "node:assert/strict"
import test from "node:test"

import {
  barTransitionFrame,
  morphMatchesDestination,
} from "../src/bar/transition.ts"

function morph(overrides = {}) {
  return {
    transitionId: "dash-morph-1",
    state: "active",
    anchorMs: 1_000,
    durationMs: 240,
    easing: "ease-out-cubic",
    source: {
      rect: { x: 12, y: 8, width: 776, height: 44 },
      radius: 18,
    },
    destination: {
      rect: { x: 0, y: 0, width: 800, height: 44 },
      radius: 0,
    },
    ...overrides,
  }
}

test("transition begins and ends at compositor-authoritative endpoints", () => {
  const accepted = morph()
  const start = barTransitionFrame(accepted, 1_000)
  const end = barTransitionFrame(accepted, 1_240)
  assert.deepEqual(start.rect, accepted.source.rect)
  assert.equal(start.radius, accepted.source.radius)
  assert.deepEqual(end.rect, accepted.destination.rect)
  assert.equal(end.radius, accepted.destination.radius)
  assert.equal(start.complete, false)
  assert.equal(end.complete, true)
})

test("transition moves monotonically without changing panel height", () => {
  const accepted = morph()
  const frames = [1_040, 1_080, 1_120, 1_160, 1_200]
    .map((time) => barTransitionFrame(accepted, time))
  for (let index = 1; index < frames.length; index += 1) {
    assert.ok(frames[index].rect.x <= frames[index - 1].rect.x)
    assert.ok(frames[index].rect.width >= frames[index - 1].rect.width)
    assert.ok(frames[index].radius <= frames[index - 1].radius)
    assert.equal(frames[index].rect.height, 44)
  }
})

test("reversal uses the accepted visible snapshot rather than an endpoint", () => {
  const forward = morph()
  const visible = barTransitionFrame(forward, 1_080)
  const reverse = morph({
    transitionId: "dash-morph-2",
    anchorMs: 1_080,
    source: { rect: visible.rect, radius: visible.radius },
    destination: forward.source,
  })
  const firstReverse = barTransitionFrame(reverse, 1_080)
  assert.deepEqual(firstReverse.rect, visible.rect)
  assert.equal(firstReverse.radius, visible.radius)
  assert.deepEqual(barTransitionFrame(reverse, 1_320).rect, forward.source.rect)
})

test("destination validation rejects stale or wrong target geometry", () => {
  const accepted = morph()
  assert.equal(morphMatchesDestination(accepted, accepted.destination), true)
  assert.equal(
    morphMatchesDestination(accepted, {
      rect: { ...accepted.destination.rect, width: 799 },
      radius: 0,
    }),
    false,
  )
})
