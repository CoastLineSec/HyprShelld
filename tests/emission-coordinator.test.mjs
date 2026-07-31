import assert from "node:assert/strict"
import test from "node:test"

import { LatestEmissionCoordinator } from "../src/surfaces/emissionCoordinator.ts"

function deferred() {
  let resolve
  let reject
  const promise = new Promise((resolvePromise, rejectPromise) => {
    resolve = resolvePromise
    reject = rejectPromise
  })
  return { promise, resolve, reject }
}

test("target emissions never overlap and a request in flight runs afterward", async () => {
  const first = deferred()
  let active = 0
  let maximumActive = 0
  let emissions = 0
  const coordinator = new LatestEmissionCoordinator(async () => {
    active += 1
    maximumActive = Math.max(maximumActive, active)
    emissions += 1
    if (emissions === 1) await first.promise
    active -= 1
  })

  const initial = coordinator.request()
  await Promise.resolve()
  const latestA = coordinator.request()
  const latestB = coordinator.request()
  first.resolve()
  await Promise.all([initial, latestA, latestB])

  assert.equal(maximumActive, 1)
  assert.equal(emissions, 2)
})

test("a request raised by an active emission drains without deadlock", async () => {
  let emissions = 0
  let coordinator
  coordinator = new LatestEmissionCoordinator(async () => {
    emissions += 1
    if (emissions === 1) void coordinator.request()
  })

  await coordinator.request()

  assert.equal(emissions, 2)
})

test("a failed emission does not block a later request", async () => {
  let emissions = 0
  const coordinator = new LatestEmissionCoordinator(async () => {
    emissions += 1
    if (emissions === 1) throw new Error("publication failed")
  })

  await assert.rejects(coordinator.request(), /publication failed/)
  await coordinator.request()

  assert.equal(emissions, 2)
})
