import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

import { DEFAULT_CONFIG } from "../src/config/defaults.ts"
import { ShellLifecycle } from "../src/application/ShellLifecycle.ts"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))
const surfaceHostSource = readFileSync(
  join(projectRoot, "src", "surfaces", "SurfaceHost.ts"),
  "utf8",
)
const applicationSource = readFileSync(
  join(projectRoot, "src", "application", "HyprShelldApplication.ts"),
  "utf8",
)

function configResult() {
  return {
    path: "/config/hyprshelld/config.json",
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

test("starts configuration before the surfaces that depend on it", async () => {
  const calls = []
  const result = configResult()
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { calls.push("config.load"); return result },
    configurationLoaded(value) { calls.push("config.apply"); assert.equal(value, result) },
    async startSurfaces(value) { calls.push("surfaces.start"); assert.equal(value, result) },
    async stopSurfaces() {},
  })
  assert.equal(await lifecycle.start(), result)
  assert.deepEqual(calls, ["config.load", "config.apply", "surfaces.start"])
})

test("starts Colors before presentation and stops in reverse order", async () => {
  const calls = []
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { calls.push("config.load"); return configResult() },
    configurationLoaded() { calls.push("config.apply") },
    async startColors() { calls.push("colors.start") },
    async stopColors() { calls.push("colors.stop") },
    async startSurfaces() { calls.push("surfaces.start") },
    async stopSurfaces() { calls.push("surfaces.stop") },
  })
  await lifecycle.start()
  await lifecycle.stop()
  assert.deepEqual(calls, [
    "config.load",
    "config.apply",
    "colors.start",
    "surfaces.start",
    "surfaces.stop",
    "colors.stop",
  ])
})

test("starts Colors, Themes, then presentation and stops in reverse order", async () => {
  const calls = []
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { calls.push("config.load"); return configResult() },
    configurationLoaded() { calls.push("config.apply") },
    async startColors() { calls.push("colors.start") },
    async stopColors() { calls.push("colors.stop") },
    async startThemes() { calls.push("themes.start") },
    async stopThemes() { calls.push("themes.stop") },
    async startSurfaces() { calls.push("surfaces.start") },
    async stopSurfaces() { calls.push("surfaces.stop") },
  })
  await lifecycle.start()
  await lifecycle.stop()
  assert.deepEqual(calls, [
    "config.load",
    "config.apply",
    "colors.start",
    "themes.start",
    "surfaces.start",
    "surfaces.stop",
    "themes.stop",
    "colors.stop",
  ])
})

test("presentation startup is native before authoritative Theme reconciliation", () => {
  const startShell = applicationSource.slice(
    applicationSource.indexOf("private async startShell"),
    applicationSource.indexOf("private async startSurfaces"),
  )
  assert.match(
    startShell,
    /this\.startSurfaces\(host, effective, NATIVE_THEME_PRESENTATION\)/,
  )
  assert.doesNotMatch(startShell, /this\.startSurfaces\(host, effective, themes\.presentation\)/)
  assert.match(startShell, /themes\.subscribe\(\(\) => \{/)
  assert.match(applicationSource, /this\.stopThemeSubscription\?\.\(\)/)
})

test("a Theme startup failure unwinds both owned services", async () => {
  const calls = []
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { return configResult() },
    configurationLoaded() {},
    async startColors() { calls.push("colors.start") },
    async stopColors() { calls.push("colors.stop") },
    async startThemes() {
      calls.push("themes.start")
      throw new Error("theme failed")
    },
    async stopThemes() { calls.push("themes.stop") },
    async startSurfaces() { calls.push("surfaces.start") },
    async stopSurfaces() { calls.push("surfaces.stop") },
  })
  await assert.rejects(lifecycle.start(), /theme failed/)
  await lifecycle.stop()
  assert.deepEqual(calls, [
    "colors.start",
    "themes.start",
    "themes.stop",
    "colors.stop",
  ])
})

test("a presentation startup failure unwinds the already-owned Colors child", async () => {
  const calls = []
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { return configResult() },
    configurationLoaded() {},
    async startColors() { calls.push("colors.start") },
    async stopColors() { calls.push("colors.stop") },
    async startSurfaces() { throw new Error("presentation failed") },
    async stopSurfaces() { calls.push("surfaces.stop") },
  })
  await assert.rejects(lifecycle.start(), /presentation failed/)
  await lifecycle.stop()
  assert.deepEqual(calls, ["colors.start", "surfaces.stop", "colors.stop"])
})

test("stopping is idempotent", async () => {
  const calls = []
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { return configResult() },
    configurationLoaded() {},
    async startSurfaces() {},
    async stopSurfaces() { calls.push("surfaces.stop") },
  })
  await lifecycle.start()
  await lifecycle.stop()
  await lifecycle.stop()
  assert.deepEqual(calls, ["surfaces.stop"])
})

test("shutdown waits for an in-progress startup before cleanup", async () => {
  const calls = []
  const configuration = deferred()
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() {
      calls.push("config.load")
      return configuration.promise
    },
    configurationLoaded() { calls.push("config.apply") },
    async startSurfaces() { calls.push("surfaces.start") },
    async stopSurfaces() { calls.push("surfaces.stop") },
  })

  const starting = lifecycle.start()
  const stopping = lifecycle.stop()
  configuration.resolve(configResult())
  await Promise.all([starting, stopping])

  assert.deepEqual(calls, [
    "config.load",
    "config.apply",
    "surfaces.start",
    "surfaces.stop",
  ])
  assert.equal(lifecycle.started, false)
})

test("a failed startup is still unwound", async () => {
  const calls = []
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { return configResult() },
    configurationLoaded() {},
    async startSurfaces() {
      calls.push("surfaces.start")
      throw new Error("surfaces failed")
    },
    async stopSurfaces() { calls.push("surfaces.stop") },
  })

  await assert.rejects(lifecycle.start(), /surfaces failed/)
  await lifecycle.stop()
  assert.deepEqual(calls, ["surfaces.start", "surfaces.stop"])
})

test("a stop failure is reported rather than swallowed", async () => {
  const lifecycle = new ShellLifecycle({
    async loadConfiguration() { return configResult() },
    configurationLoaded() {},
    async startSurfaces() {},
    async stopSurfaces() { throw new Error("surface stop failed") },
  })

  await lifecycle.start()
  await assert.rejects(lifecycle.stop(), /surface stop failed/)
})

// The subsystem ordering that ShellLifecycle used to own now lives inside the
// surface host, where it stays on one side of the eventual process boundary.
// The host is GTK-coupled and cannot be constructed under node, so the order
// and the partial-start unwind are asserted against its source.
test("the surface host starts compositor, glass, then surfaces", () => {
  const start = surfaceHostSource.slice(
    surfaceHostSource.indexOf("private async startOnce("),
    surfaceHostSource.indexOf("async apply("),
  )
  const order = [
    "this.eventMonitor.start",
    "this.hyprland.start",
    "this.fluidGlass.start",
    "this.surfaces.start()",
  ].map((marker) => {
    const at = start.indexOf(marker)
    assert.notEqual(at, -1, `${marker} is missing from the host start path`)
    return at
  })
  assert.deepEqual(
    [...order].sort((left, right) => left - right),
    order,
    "host startup order changed",
  )
})

test("the surface host unwinds a partial start", () => {
  // Scoped to start() itself. A whole-file match would be satisfied by the
  // teardown call in stop(), which is not the same guarantee.
  const start = surfaceHostSource.slice(
    surfaceHostSource.indexOf("async start(configuration"),
    surfaceHostSource.indexOf("private async startOnce("),
  )
  assert.match(start, /catch[\s\S]*await this\.teardown\(\)/)
  assert.match(start, /throw error/)
  for (const flag of [
    "hyprlandStarted",
    "fluidGlassStarted",
    "surfacesStarted",
  ]) {
    assert.match(
      surfaceHostSource,
      new RegExp(`if \\(this\\.${flag}\\)`),
      `${flag} does not gate its own teardown`,
    )
  }
})

test("the surface host tears down in reverse dependency order", () => {
  const teardown = surfaceHostSource.slice(
    surfaceHostSource.indexOf("private async teardown("),
  )
  const order = [
    "this.clock.stop()",
    "this.fluidGlass.setDesiredTargets([])",
    "this.fluidGlass.stop()",
    "this.hyprland.stop()",
    "this.surfaces.stop()",
  ].map((marker) => {
    const at = teardown.indexOf(marker)
    assert.notEqual(at, -1, `${marker} is missing from the host teardown`)
    return at
  })
  assert.deepEqual(
    [...order].sort((left, right) => left - right),
    order,
    "host teardown order changed",
  )
})
