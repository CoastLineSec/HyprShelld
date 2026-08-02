import assert from "node:assert/strict"
import test from "node:test"

import { ConfigurationReloadController } from "../src/config/ConfigurationReloadController.ts"
import { DEFAULT_CONFIG } from "../src/config/defaults.ts"
import { validateConfigDocument } from "../src/config/validation.ts"

function result(validity, glassLevel = 0.5) {
  return {
    path: "/config/hyprglassshell/config.json",
    validity,
    effective: {
      ...DEFAULT_CONFIG,
      fluidGlass: {
        ...DEFAULT_CONFIG.fluidGlass,
        material: {
          ...DEFAULT_CONFIG.fluidGlass.material,
          glassLevel,
        },
      },
    },
    diagnostics: [],
    rawText: null,
    parsed: null,
  }
}

function deferred() {
  let resolve
  let reject
  const promise = new Promise((resolvePromise, rejectPromise) => {
    resolve = resolvePromise
    reject = rejectPromise
  })
  return { promise, resolve, reject }
}

test("applies valid, migrated, recovered, and default configurations", async () => {
  const queue = [
    result("valid", 0.2),
    result("migrated", 0.3),
    result("recovered", 0.4),
    result("defaults", 0.5),
  ]
  const applied = []
  const reports = []
  const controller = new ConfigurationReloadController({
    load: async () => queue.shift(),
    apply: async (loaded) => applied.push(loaded.effective.fluidGlass.material.glassLevel),
    applied: (loaded) => reports.push(loaded.validity),
    rejected: () => assert.fail("reload should not be rejected"),
    failed: (error) => assert.fail(error),
  })

  await controller.request()
  await controller.request()
  await controller.request()
  await controller.request()

  assert.deepEqual(applied, [0.2, 0.3, 0.4, 0.5])
  assert.deepEqual(reports, ["valid", "migrated", "recovered", "defaults"])
})

test("leaves running values unchanged for invalid and unsupported files", async () => {
  const queue = [result("invalid"), result("unsupported")]
  const rejected = []
  const controller = new ConfigurationReloadController({
    load: async () => queue.shift(),
    apply: async () => assert.fail("rejected configuration must not be applied"),
    applied: () => assert.fail("rejected configuration must not be reported as applied"),
    rejected: (loaded) => rejected.push(loaded.validity),
    failed: (error) => assert.fail(error),
  })

  await controller.request()
  await controller.request()

  assert.deepEqual(rejected, ["invalid", "unsupported"])
})

test("invalid floating geometry cannot replace the running panel definition", async () => {
  const invalid = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{
        id: "dash1",
        floatingGeometry: {
          margins: { left: -1 },
        },
      }],
    },
  })
  const applied = []
  const rejected = []
  const controller = new ConfigurationReloadController({
    load: async () => ({
      ...invalid,
      path: "/config/hyprglassshell/config.json",
      rawText: null,
    }),
    apply: async (loaded) => applied.push(loaded.effective.dashPanels),
    applied: () => assert.fail("invalid geometry must not be applied"),
    rejected: (loaded) => rejected.push(loaded.validity),
    failed: (error) => assert.fail(error),
  })

  await controller.request()
  assert.deepEqual(applied, [])
  assert.deepEqual(rejected, ["invalid"])
})

test("invalid per-panel Fluid Glass cannot replace the running definition", async () => {
  const invalid = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{
        id: "dash1",
        fluidGlassEnabled: "disabled",
      }],
    },
  })
  const applied = []
  const rejected = []
  const controller = new ConfigurationReloadController({
    load: async () => ({
      ...invalid,
      path: "/config/hyprglassshell/config.json",
      rawText: null,
    }),
    apply: async (loaded) => applied.push(loaded.effective.dashPanels),
    applied: () => assert.fail("invalid panel policy must not be applied"),
    rejected: (loaded) => rejected.push(loaded.validity),
    failed: (error) => assert.fail(error),
  })

  await controller.request()
  assert.deepEqual(applied, [])
  assert.deepEqual(rejected, ["invalid"])
})

test("serializes reloads and coalesces requests made during an active load", async () => {
  const first = deferred()
  const second = deferred()
  const loads = [first, second]
  const applied = []
  let activeLoads = 0
  let maximumActiveLoads = 0
  let loadCount = 0
  const controller = new ConfigurationReloadController({
    load: async () => {
      const current = loads[loadCount++]
      activeLoads += 1
      maximumActiveLoads = Math.max(maximumActiveLoads, activeLoads)
      try {
        return await current.promise
      } finally {
        activeLoads -= 1
      }
    },
    apply: async (loaded) => {
      applied.push(loaded.effective.fluidGlass.material.glassLevel)
    },
    applied: () => undefined,
    rejected: () => assert.fail("reload should not be rejected"),
    failed: (error) => assert.fail(error),
  })

  const initial = controller.request()
  const queuedOne = controller.request()
  const queuedTwo = controller.request()
  first.resolve(result("valid", 0.2))
  await Promise.resolve()
  second.resolve(result("valid", 0.8))
  await Promise.all([initial, queuedOne, queuedTwo])

  assert.equal(loadCount, 2)
  assert.equal(maximumActiveLoads, 1)
  assert.deepEqual(applied, [0.2, 0.8])
})

test("reports a failed application and remains usable", async () => {
  const queue = [result("valid", 0.2), result("valid", 0.8)]
  const failures = []
  const applied = []
  let attempts = 0
  const controller = new ConfigurationReloadController({
    load: async () => queue.shift(),
    apply: async (loaded) => {
      attempts += 1
      if (attempts === 1) throw new Error("publish failed")
      applied.push(loaded.effective.fluidGlass.material.glassLevel)
    },
    applied: () => undefined,
    rejected: () => assert.fail("reload should not be rejected"),
    failed: (error) => failures.push(error.message),
  })

  await controller.request()
  await controller.request()

  assert.deepEqual(failures, ["publish failed"])
  assert.deepEqual(applied, [0.8])
})

test("services a request racing the drain loop's own completion", async () => {
  let loads = 0
  let raced = null
  const controller = new ConfigurationReloadController({
    load: async () => {
      loads += 1
      return result("valid")
    },
    apply: async () => {},
    applied: () => {
      if (raced === null) {
        // Queued during the final loop iteration, this lands after drain()
        // exits its loop but before the cleanup callback clears `running` —
        // the exact window where a request used to be silently dropped.
        queueMicrotask(() => {
          raced = controller.request()
        })
      }
    },
    rejected: () => {},
    failed: () => {},
  })

  await controller.request()
  assert.notEqual(raced, null)
  await raced
  assert.equal(loads, 2)
})
