import assert from "node:assert/strict"
import test from "node:test"

import { DEFAULT_CONFIG } from "../src/config/defaults.ts"
import { ShellLifecycle } from "../src/application/ShellLifecycle.ts"

function configResult() {
  return {
    path: "/config/hyprglassshell/config.json",
    validity: "defaults",
    effective: DEFAULT_CONFIG,
    diagnostics: [],
    rawText: null,
    parsed: null,
  }
}

function deferred() {
  let resolve
  const promise = new Promise((done) => { resolve = done })
  return { promise, resolve }
}

test("starts services in configuration, Hyprland, Fluid Glass, surface order", async () => {
  const calls = []
  const result = configResult()
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { calls.push("config.load"); return result },
    configurationLoaded(value) { calls.push("config.apply"); assert.equal(value, result) },
    async startHyprland() { calls.push("hyprland.start") },
    async startFluidGlass(value) { calls.push("fluid.start"); assert.equal(value, result) },
    startSurfaces() { calls.push("surfaces.start") },
    stopSurfaceTargetChanges() {},
    async clearDesiredTargets() {},
    async stopFluidGlass() {},
    stopHyprland() {},
    stopSurfaces() {},
  })
  assert.equal(await lifecycle.start(), result)
  assert.deepEqual(calls, [
    "config.load",
    "config.apply",
    "hyprland.start",
    "fluid.start",
    "surfaces.start",
  ])
})

test("stops target changes before clearing and closing services", async () => {
  const calls = []
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { return configResult() },
    configurationLoaded() {},
    async startHyprland() {},
    async startFluidGlass() {},
    startSurfaces() {},
    stopSurfaceTargetChanges() { calls.push("targets.stop") },
    async clearDesiredTargets() { calls.push("targets.clear") },
    async stopFluidGlass() { calls.push("fluid.stop") },
    stopHyprland() { calls.push("hyprland.stop") },
    stopSurfaces() { calls.push("surfaces.stop") },
  })
  await lifecycle.start()
  await lifecycle.stop()
  assert.deepEqual(calls, [
    "targets.stop",
    "targets.clear",
    "fluid.stop",
    "hyprland.stop",
    "surfaces.stop",
  ])
  await lifecycle.stop()
  assert.equal(calls.length, 5)
})

test("shutdown waits for an in-progress startup before ordered cleanup", async () => {
  const calls = []
  const configuration = deferred()
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() {
      calls.push("config.load")
      return configuration.promise
    },
    configurationLoaded() { calls.push("config.apply") },
    async startHyprland() { calls.push("hyprland.start") },
    async startFluidGlass() { calls.push("fluid.start") },
    startSurfaces() { calls.push("surfaces.start") },
    stopSurfaceTargetChanges() { calls.push("targets.stop") },
    async clearDesiredTargets() { calls.push("targets.clear") },
    async stopFluidGlass() { calls.push("fluid.stop") },
    stopHyprland() { calls.push("hyprland.stop") },
    stopSurfaces() { calls.push("surfaces.stop") },
  })

  const starting = lifecycle.start()
  const stopping = lifecycle.stop()
  configuration.resolve(configResult())
  await Promise.all([starting, stopping])

  assert.deepEqual(calls, [
    "config.load",
    "config.apply",
    "hyprland.start",
    "fluid.start",
    "surfaces.start",
    "targets.stop",
    "targets.clear",
    "fluid.stop",
    "hyprland.stop",
    "surfaces.stop",
  ])
  assert.equal(lifecycle.started, false)
})

test("partial startup failure is unwound without skipping later cleanup", async () => {
  const calls = []
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { return configResult() },
    configurationLoaded() {},
    async startHyprland() { calls.push("hyprland.start") },
    async startFluidGlass() {
      calls.push("fluid.start")
      throw new Error("fluid failed")
    },
    startSurfaces() { calls.push("surfaces.start") },
    stopSurfaceTargetChanges() { calls.push("targets.stop") },
    async clearDesiredTargets() { calls.push("targets.clear") },
    async stopFluidGlass() { calls.push("fluid.stop") },
    stopHyprland() { calls.push("hyprland.stop") },
    stopSurfaces() { calls.push("surfaces.stop") },
  })

  await assert.rejects(lifecycle.start(), /fluid failed/)
  await lifecycle.stop()
  assert.deepEqual(calls, [
    "hyprland.start",
    "fluid.start",
    "targets.clear",
    "fluid.stop",
    "hyprland.stop",
  ])
})

test("cleanup continues after an earlier stop hook fails", async () => {
  const calls = []
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { return configResult() },
    configurationLoaded() {},
    async startHyprland() {},
    async startFluidGlass() {},
    startSurfaces() {},
    stopSurfaceTargetChanges() {
      calls.push("targets.stop")
      throw new Error("target stop failed")
    },
    async clearDesiredTargets() { calls.push("targets.clear") },
    async stopFluidGlass() { calls.push("fluid.stop") },
    stopHyprland() { calls.push("hyprland.stop") },
    stopSurfaces() { calls.push("surfaces.stop") },
  })

  await lifecycle.start()
  await assert.rejects(lifecycle.stop(), /target stop failed/)
  assert.deepEqual(calls, [
    "targets.stop",
    "targets.clear",
    "fluid.stop",
    "hyprland.stop",
    "surfaces.stop",
  ])
})
