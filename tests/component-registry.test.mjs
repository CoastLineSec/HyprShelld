import assert from "node:assert/strict"
import test from "node:test"

import { ComponentRegistry } from "../src/supervision/ComponentRegistry.ts"

/**
 * @param {string} id
 * @param {{ count: number }} restarted
 * @returns {import("../src/supervision/ComponentRegistry.ts").RegisteredComponent}
 */
function component(id, restarted) {
  return {
    id,
    get health() {
      return {
        id,
        kind: "service",
        state: "operational",
        restarts: restarted.count,
        lastExitStatus: null,
        lastFailureCode: null,
        desiredConfigurationGeneration: 1,
        appliedConfigurationGeneration: 1,
        protocolVersion: 1,
        nextRestartDelayMs: null,
      }
    },
    async restart() {
      restarted.count += 1
    },
  }
}

test("named component health is deterministic and remains live", async () => {
  const registry = new ComponentRegistry()
  const dashRestarts = { count: 0 }
  const colorsRestarts = { count: 0 }
  registry.register(component("dash", dashRestarts))
  registry.register(component("colors", colorsRestarts))

  assert.deepEqual(registry.health.map(({ id }) => id), ["colors", "dash"])
  assert.equal(registry.has("dash"), true)
  assert.equal(registry.has("missing"), false)
  assert.equal(await registry.restart("dash"), true)
  assert.equal(dashRestarts.count, 1)
  assert.equal(colorsRestarts.count, 0)
  assert.equal(registry.health.find(({ id }) => id === "dash").restarts, 1)
  assert.equal(await registry.restart("missing"), false)
})

test("component IDs are unique and can be released", () => {
  const registry = new ComponentRegistry()
  const restarts = { count: 0 }
  registry.register(component("dash", restarts))
  assert.throws(
    () => registry.register(component("dash", restarts)),
    /already registered/,
  )
  registry.unregister("dash")
  assert.equal(registry.has("dash"), false)
  registry.register(component("dash", restarts))
  assert.equal(registry.has("dash"), true)
})
