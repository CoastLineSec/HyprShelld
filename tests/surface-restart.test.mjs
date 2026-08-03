import assert from "node:assert/strict"
import test from "node:test"

import {
  SURFACE_RESTART_BURST_LIMIT,
  SURFACE_RESTART_BURST_WINDOW_MS,
  SURFACE_RESTART_MAX_DELAY_MS,
  LineAssembler,
  decideSurfaceRestart,
  surfaceRestartDelayMs,
} from "../src/surfaces/protocol.ts"

test("the process channel preserves UTF-8 split across byte chunks", () => {
  const assembler = new LineAssembler()
  const payload = new TextEncoder().encode(
    '{"displayName":"M\u00fcsic \ud83c\udfb5"}\n',
  )
  const split = payload.indexOf(0xc3) + 1

  assert.deepEqual(assembler.pushBytes(payload.subarray(0, split)), [])
  assert.deepEqual(assembler.pushBytes(payload.subarray(split)), [
    '{"displayName":"M\u00fcsic \ud83c\udfb5"}',
  ])
})

test("reset discards partial UTF-8 from the previous process generation", () => {
  const assembler = new LineAssembler()
  assembler.pushBytes(Uint8Array.from([0xe2]))
  assembler.reset()

  assert.deepEqual(
    assembler.pushBytes(new TextEncoder().encode('{"type":"ready"}\n')),
    ['{"type":"ready"}'],
  )
})

/** Runs a crash loop and reports what the supervisor decided each time. */
function crashLoop({ count, gapMs = 0, start = 1_000 }) {
  const outcomes = []
  let failures = []
  let clock = start
  for (let index = 0; index < count; index += 1) {
    const decision = decideSurfaceRestart(failures, clock)
    failures = decision.recentFailures
    outcomes.push({ action: decision.action, delayMs: decision.delayMs })
    // The next failure happens after the backoff, plus however long the child
    // survived before dying again.
    clock += decision.delayMs + gapMs
  }
  return outcomes
}

test("the first restart is immediate and later ones back off to a cap", () => {
  assert.equal(surfaceRestartDelayMs(0), 0)
  assert.equal(surfaceRestartDelayMs(1), 1_000)
  assert.equal(surfaceRestartDelayMs(2), 2_000)
  assert.equal(surfaceRestartDelayMs(3), 4_000)
  assert.equal(surfaceRestartDelayMs(4), 8_000)
  assert.equal(surfaceRestartDelayMs(5), SURFACE_RESTART_MAX_DELAY_MS)
  assert.equal(surfaceRestartDelayMs(40), SURFACE_RESTART_MAX_DELAY_MS)
})

test("a negative or zero failure count never produces a negative delay", () => {
  assert.equal(surfaceRestartDelayMs(-1), 0)
  assert.equal(surfaceRestartDelayMs(0), 0)
})

test("an instant crash loop restarts to the burst limit then gives up", () => {
  const outcomes = crashLoop({ count: SURFACE_RESTART_BURST_LIMIT + 1 })

  assert.deepEqual(
    outcomes.map(({ action }) => action),
    ["restart", "restart", "restart", "restart", "restart", "give-up"],
    "five restarts, then the process is left down",
  )
  assert.deepEqual(
    outcomes.slice(0, SURFACE_RESTART_BURST_LIMIT).map(({ delayMs }) => delayMs),
    [0, 1_000, 2_000, 4_000, 8_000],
  )
})

test("the whole burst fits inside the window, so the limit can be reached", () => {
  const spent = [0, 1_000, 2_000, 4_000, 8_000].reduce((a, b) => a + b, 0)
  assert.ok(
    spent < SURFACE_RESTART_BURST_WINDOW_MS,
    `backoff spends ${spent}ms of a ${SURFACE_RESTART_BURST_WINDOW_MS}ms window; ` +
      "if it exceeded the window the earliest failures would age out and the " +
      "supervisor would respawn forever",
  )
})

test("giving up is sticky while failures keep arriving", () => {
  const outcomes = crashLoop({ count: SURFACE_RESTART_BURST_LIMIT + 4 })
  assert.deepEqual(
    outcomes.slice(SURFACE_RESTART_BURST_LIMIT).map(({ action }) => action),
    ["give-up", "give-up", "give-up", "give-up"],
  )
})

test("a process that survives past the window is restarted indefinitely", () => {
  const outcomes = crashLoop({
    count: 20,
    gapMs: SURFACE_RESTART_BURST_WINDOW_MS + 1,
  })
  assert.ok(
    outcomes.every(({ action }) => action === "restart"),
    "a slow flapper is not a crash loop and must keep being restarted",
  )
  assert.ok(
    outcomes.every(({ delayMs }) => delayMs === 0),
    "each failure is alone in its window, so every restart is immediate",
  )
})

test("failures exactly at the window edge are forgotten", () => {
  const atEdge = decideSurfaceRestart([0], SURFACE_RESTART_BURST_WINDOW_MS)
  assert.deepEqual(
    atEdge.recentFailures,
    [SURFACE_RESTART_BURST_WINDOW_MS],
    "a failure a full window old is outside the window",
  )

  const insideEdge = decideSurfaceRestart([0], SURFACE_RESTART_BURST_WINDOW_MS - 1)
  assert.equal(insideEdge.recentFailures.length, 2)
})

test("a failure one millisecond inside the window still counts toward the limit", () => {
  const nearlyExpired = Array.from(
    { length: SURFACE_RESTART_BURST_LIMIT },
    (_unused, index) => index,
  )
  const decision = decideSurfaceRestart(
    nearlyExpired,
    SURFACE_RESTART_BURST_WINDOW_MS - 1,
  )
  assert.equal(decision.action, "give-up")
})

test("the decision does not mutate the failure list it was given", () => {
  const failures = [10, 20]
  const snapshot = [...failures]
  decideSurfaceRestart(failures, 30)
  assert.deepEqual(failures, snapshot)
})

test("a recovered process starts its next burst from an immediate restart", () => {
  // Four quick failures, then a long healthy run, then a fresh failure.
  let failures = []
  let clock = 0
  for (let index = 0; index < 4; index += 1) {
    const decision = decideSurfaceRestart(failures, clock)
    failures = decision.recentFailures
    clock += decision.delayMs
  }
  const afterRecovery = decideSurfaceRestart(
    failures,
    clock + SURFACE_RESTART_BURST_WINDOW_MS + 1,
  )
  assert.equal(afterRecovery.action, "restart")
  assert.equal(
    afterRecovery.delayMs,
    0,
    "an unrelated later failure must not inherit the old backoff",
  )
})
