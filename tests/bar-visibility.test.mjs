import assert from "node:assert/strict"
import test from "node:test"

import { LatestVisibilityCoordinator } from "../src/bar/visibility.ts"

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

test("a failed apply reports the error and the queue keeps draining", async () => {
  let releaseFirst = /** @type {(value?: unknown) => void} */ (() => {})
  const first = new Promise((resolve) => {
    releaseFirst = resolve
  })
  const failures = []
  const applied = []
  const coordinator = new LatestVisibilityCoordinator(
    async (state) => {
      applied.push(state)
      if (state === "fullscreen") {
        await first
        throw new Error("reconcile failed")
      }
    },
    () => {},
    (error) => failures.push(error),
  )
  coordinator.request("fullscreen")
  coordinator.request("normal")
  releaseFirst()
  // whenIdle surfaces the failed run's rejection to its caller; the queue
  // itself keeps draining, so a second wait covers the requeued request.
  await coordinator.whenIdle().catch(() => {})
  await coordinator.whenIdle()
  // The failure surfaced and did not strand the newer request.
  assert.equal(failures.length, 1)
  assert.match(String(failures[0]), /reconcile failed/)
  assert.deepEqual(applied, ["fullscreen", "normal"])
})
