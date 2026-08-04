import assert from "node:assert/strict"
import { spawn, spawnSync } from "node:child_process"
import {
  accessSync,
  chmodSync,
  closeSync,
  copyFileSync,
  existsSync,
  mkdtempSync,
  mkdirSync,
  readFileSync,
  readdirSync,
  rmSync,
  openSync,
  statSync,
  writeFileSync,
  constants,
} from "node:fs"
import { delimiter, dirname, isAbsolute, join } from "node:path"
import { fileURLToPath } from "node:url"
import { assertBundleIsFresh } from "./bundleFreshness.mjs"

const projectRoot = dirname(dirname(dirname(fileURLToPath(import.meta.url))))
assertBundleIsFresh(projectRoot)
const shellExecutable = join(projectRoot, "build", "hyprshelld")
const REQUIRED_TOOLS = [
  "Hyprland",
  "hyprctl",
  "dbus-run-session",
  "gdbus",
  "gjs",
]
const START_TIMEOUT_MS = 15_000
const COMMAND_TIMEOUT_MS = 3_000
const POLL_INTERVAL_MS = 100

class RuntimeSkip extends Error {}

function toolPath(name) {
  for (const directory of (process.env.PATH ?? "").split(delimiter)) {
    if (!directory) continue
    const candidate = join(directory, name)
    try {
      accessSync(candidate, constants.X_OK)
      return candidate
    } catch {}
  }
  return ""
}

function run(argv, options = {}) {
  const result = spawnSync(argv[0], argv.slice(1), {
    cwd: projectRoot,
    encoding: "utf8",
    timeout: options.timeoutMs ?? COMMAND_TIMEOUT_MS,
    env: options.env ?? process.env,
  })
  return {
    status: result.status,
    signal: result.signal,
    error: result.error,
    stdout: result.stdout ?? "",
    stderr: result.stderr ?? "",
  }
}

function sleep(milliseconds) {
  return new Promise((resolvePromise) => setTimeout(resolvePromise, milliseconds))
}

async function poll(description, callback, timeoutMs = START_TIMEOUT_MS) {
  const deadline = Date.now() + timeoutMs
  let lastError = null
  while (Date.now() < deadline) {
    try {
      const value = await callback()
      if (value) return value
    } catch (error) {
      if (error instanceof RuntimeSkip) throw error
      lastError = error
    }
    await sleep(POLL_INTERVAL_MS)
  }
  const suffix = lastError instanceof Error ? `: ${lastError.message}` : ""
  throw new Error(`Timed out waiting for ${description}${suffix}`)
}

function discoverInstance(runtimeRoot) {
  const hyprRoot = join(runtimeRoot, "hypr")
  if (!existsSync(hyprRoot)) return null
  for (const entry of readdirSync(hyprRoot, { withFileTypes: true })) {
    if (!entry.isDirectory()) continue
    const instanceRoot = join(hyprRoot, entry.name)
    if (
      existsSync(join(instanceRoot, ".socket.sock")) &&
      existsSync(join(instanceRoot, ".socket2.sock"))
    ) {
      return entry.name
    }
  }
  return null
}

function discoverWaylandDisplay(runtimeRoot) {
  for (const name of readdirSync(runtimeRoot)) {
    if (!/^wayland-[0-9]+$/.test(name)) continue
    const path = join(runtimeRoot, name)
    try {
      if (statSync(path).isSocket()) return path
    } catch {}
  }
  return null
}

function nestedCommand(environment, instance, argv) {
  const primaryInstance = process.env.HYPRLAND_INSTANCE_SIGNATURE ?? ""
  assert.ok(instance, "nested Hyprland instance is empty")
  assert.notEqual(
    instance,
    primaryInstance,
    "refusing to mutate the primary Hyprland instance",
  )
  return run(["hyprctl", "--instance", instance, ...argv], {
    env: { ...environment, HYPRLAND_INSTANCE_SIGNATURE: instance },
  })
}

function nestedJson(environment, instance, command) {
  const result = nestedCommand(
    environment,
    instance,
    ["-j", command],
  )
  assert.equal(result.status, 0, result.stderr || result.stdout)
  return JSON.parse(result.stdout)
}

// Surfaces processes belonging to this nested run only. Matching on the module
// path alone would also find the developer's own desktop, and this test kills
// what it finds.
function surfacesProcessIds(environment) {
  const result = run(["pgrep", "-f", "hyprshelld-surfaces.js"])
  if (result.status !== 0) return []
  return result.stdout
    .split("\n")
    .map((line) => Number.parseInt(line.trim(), 10))
    .filter((pid) => Number.isSafeInteger(pid) && pid > 0)
    .filter((pid) => {
      const runtimeDir = readProcessEnvironment(pid).get("XDG_RUNTIME_DIR")
      return runtimeDir === environment.XDG_RUNTIME_DIR
    })
}

function colorsProcessIds(environment) {
  return processIdsForModule("hyprshelld-colord.js", environment)
}

function settingsProcessIds(environment) {
  return processIdsForModule("hyprshelld-settings.js", environment)
}

function processIdsForModule(moduleName, environment) {
  const result = run(["pgrep", "-f", moduleName])
  if (result.status !== 0) return []
  return result.stdout
    .split("\n")
    .map((line) => Number.parseInt(line.trim(), 10))
    .filter((pid) => Number.isSafeInteger(pid) && pid > 0)
    .filter((pid) => {
      const runtimeDir = readProcessEnvironment(pid).get("XDG_RUNTIME_DIR")
      return runtimeDir === environment.XDG_RUNTIME_DIR
    })
    .sort((left, right) => left - right)
}

function readProcessEnvironment(pid) {
  const values = new Map()
  let raw = ""
  try {
    raw = readFileSync(`/proc/${pid}/environ`, "utf8")
  } catch {
    return values
  }
  for (const entry of raw.split("\0")) {
    const at = entry.indexOf("=")
    if (at > 0) values.set(entry.slice(0, at), entry.slice(at + 1))
  }
  return values
}

function shellStatus(environment) {
  const result = run([shellExecutable, "status"], { env: environment })
  if (result.status !== 0) return null
  const parsed = JSON.parse(result.stdout)
  return parsed?.ok ? parsed.result : null
}

function dashComponent(status) {
  return status?.components?.find(({ id }) => id === "dash") ?? null
}

function colorsComponent(status) {
  return status?.components?.find(({ id }) => id === "colors") ?? null
}

function themesComponent(status) {
  return status?.components?.find(({ id }) => id === "themes") ?? null
}

function assertFloatingGeometry(output, width) {
  assert.equal(output.attachment, "floating")
  assert.equal(output.attachmentReason, "active-workspace-not-maximized")
  assert.equal(output.edge, "top")
  assert.equal(output.orientation, "horizontal")
  assert.deepEqual(output.geometry, {
    edge: "top",
    orientation: "horizontal",
    anchors: ["top", "left", "right"],
    margins: { top: 8, right: 12, bottom: 8, left: 12 },
    thickness: 44,
    primarySpan: width,
    visibleSpan: width - 24,
    reservedExtent: 60,
    envelopeExtent: 60,
    monitorRect: { x: 12, y: 8, width: width - 24, height: 44 },
    surfaceRect: { x: 12, y: 8, width: width - 24, height: 44 },
    cornerRadii: {
      topLeft: 18,
      topRight: 18,
      bottomRight: 18,
      bottomLeft: 18,
    },
    fluidGlassShape: "rounded-rect",
  })
  assert.equal(output.transition.envelopeExtent, 60)
  assert.equal(output.transition.exclusiveZone, 60)
}

function assertAttachedGeometry(output, width) {
  assert.equal(output.attachment, "attached")
  assert.equal(output.attachmentReason, "active-workspace-maximized")
  assert.equal(output.edge, "top")
  assert.equal(output.orientation, "horizontal")
  assert.deepEqual(output.geometry, {
    edge: "top",
    orientation: "horizontal",
    anchors: ["top", "left", "right"],
    margins: { top: 0, right: 0, bottom: 0, left: 0 },
    thickness: 44,
    primarySpan: width,
    visibleSpan: width,
    reservedExtent: 44,
    envelopeExtent: 44,
    monitorRect: { x: 0, y: 0, width, height: 44 },
    surfaceRect: { x: 0, y: 0, width, height: 44 },
    cornerRadii: {
      topLeft: 0,
      topRight: 0,
      bottomRight: 0,
      bottomLeft: 0,
    },
    fluidGlassShape: "rounded-rect",
  })
  assert.equal(
    output.transition.envelopeExtent,
    44,
    `attached transition drifted: ${JSON.stringify(output.transition)}`,
  )
  assert.equal(output.transition.exclusiveZone, 44)
}

function resolvedMonitorWidth(output) {
  return output.geometry.monitorRect.width +
    output.geometry.margins.left +
    output.geometry.margins.right
}

function applicationNameOwned(
  environment,
  name = "io.github.coastlinesec.hyprshelld",
) {
  const result = run(
    [
      "gdbus",
      "call",
      "--session",
      "--dest",
      "org.freedesktop.DBus",
      "--object-path",
      "/org/freedesktop/DBus",
      "--method",
      "org.freedesktop.DBus.NameHasOwner",
      name,
    ],
    { env: environment },
  )
  if (result.status !== 0) {
    throw new Error(result.stderr || result.stdout || "D-Bus ownership query failed")
  }
  return result.stdout.includes("true")
}

function collectStrings(value, output = []) {
  if (typeof value === "string") {
    output.push(value)
  } else if (Array.isArray(value)) {
    for (const item of value) collectStrings(item, output)
  } else if (value && typeof value === "object") {
    for (const [key, item] of Object.entries(value)) {
      output.push(key)
      collectStrings(item, output)
    }
  }
  return output
}

function collectLayerRecords(value, output = []) {
  if (Array.isArray(value)) {
    for (const item of value) collectLayerRecords(item, output)
  } else if (value && typeof value === "object") {
    if (
      typeof value.namespace === "string" &&
      Number.isFinite(value.w) &&
      Number.isFinite(value.h)
    ) {
      output.push(value)
    }
    for (const item of Object.values(value)) {
      collectLayerRecords(item, output)
    }
  }
  return output
}

function assertLayerEnvelope(
  environment,
  instance,
  namespace,
  orientation,
  extent,
  description,
) {
  const matching = collectLayerRecords(
    nestedJson(environment, instance, "layers"),
  ).filter((layer) => layer.namespace === namespace)
  assert.equal(
    matching.length,
    1,
    `${description} expected exactly one layer record`,
  )
  assert.equal(
    orientation === "horizontal" ? matching[0].h : matching[0].w,
    extent,
    `${description} layer surface exceeded its fixed envelope`,
  )
}

async function stopProcessGroup(child) {
  if (!child || !processGroupAlive(child.pid)) return true
  try {
    process.kill(-child.pid, "SIGTERM")
  } catch {}
  const deadline = Date.now() + 3_000
  while (processGroupAlive(child.pid) && Date.now() < deadline) {
    await sleep(50)
  }
  if (processGroupAlive(child.pid)) {
    try {
      process.kill(-child.pid, "SIGKILL")
    } catch {}
    const killDeadline = Date.now() + 1_000
    while (processGroupAlive(child.pid) && Date.now() < killDeadline) {
      await sleep(25)
    }
  }
  return !processGroupAlive(child.pid)
}

function processGroupAlive(processGroupId) {
  try {
    process.kill(-processGroupId, 0)
    return true
  } catch {
    return false
  }
}

function printLogs(root) {
  for (const name of [
    "hyprland.stdout.log",
    "hyprland.stderr.log",
    "hyprshelld.stdout.log",
    "hyprshelld.stderr.log",
  ]) {
    const path = join(root, name)
    if (!existsSync(path)) continue
    const contents = readFileSync(path, "utf8").trim()
    if (contents) process.stderr.write(`\n--- ${name} ---\n${contents}\n`)
  }
}

async function executeHarness() {
  for (const tool of REQUIRED_TOOLS) {
    if (!toolPath(tool)) throw new RuntimeSkip(`${tool} is not available`)
  }
  if (!existsSync(shellExecutable)) {
    throw new Error("build/hyprshelld does not exist; run npm run bundle first")
  }

  const parentRuntime = process.env.XDG_RUNTIME_DIR
  const parentDisplay = process.env.WAYLAND_DISPLAY
  if (!parentRuntime || !parentDisplay) {
    throw new RuntimeSkip("a parent Wayland session is required")
  }
  const parentSocket = isAbsolute(parentDisplay)
    ? parentDisplay
    : join(parentRuntime, parentDisplay)
  if (!existsSync(parentSocket)) {
    throw new RuntimeSkip(`parent Wayland socket does not exist: ${parentSocket}`)
  }

  // Hyprland's IPC sockets have the platform's short Unix-socket path limit.
  const root = mkdtempSync("/tmp/hyprshelld-")
  const runtimeRoot = root
  const configHome = join(root, "config")
  const stateHome = join(root, "state")
  const cacheHome = join(root, "cache")
  const home = join(root, "home")
  for (const path of [configHome, stateHome, cacheHome, home]) {
    mkdirSync(path, { recursive: true })
  }
  chmodSync(runtimeRoot, 0o700)

  const configPath = join(root, "hyprland.conf")
  const clientPath = join(root, "runtime-client.mjs")
  writeFileSync(
    configPath,
    [
      "monitor = ,1280x720@60,auto,1",
      "general {",
      "    gaps_in = 0",
      "    gaps_out = 0",
      "    border_size = 1",
      "}",
      "decoration {",
      "    rounding = 0",
      "    blur {",
      "        enabled = false",
      "    }",
      "}",
      "animations {",
      "    enabled = false",
      "}",
      "misc {",
      "    disable_hyprland_logo = true",
      "    disable_splash_rendering = true",
      "}",
      "",
    ].join("\n"),
    { mode: 0o600 },
  )
  writeFileSync(
    clientPath,
    [
      'import Gtk from "gi://Gtk?version=4.0"',
      "const identity = ARGV[0] ?? \"one\"",
      "const title = `HyprShelld runtime ${identity}`",
      "const application = new Gtk.Application({",
      "  application_id: `io.github.coastlinesec.hyprshelld.runtime.${identity}`,",
      "})",
      "application.connect(\"activate\", () => {",
      "  const window = new Gtk.ApplicationWindow({",
      "    application,",
      "    title,",
      "    default_width: 480,",
      "    default_height: 320,",
      "  })",
      "  window.set_child(new Gtk.Label({ label: title }))",
      "  window.present()",
      "})",
      "application.run([])",
      "",
    ].join("\n"),
    { mode: 0o600 },
  )
  const shellConfigRoot = join(configHome, "hyprshelld")
  const shellConfigPath = join(shellConfigRoot, "config.json")
  const writeDashPanelConfig = (
    displayName,
    enabled,
    monitorTarget = { mode: "all" },
    floatingGeometry,
    fluidGlassEnabled = true,
    globalFluidGlassEnabled = false,
    edge = "top",
    anchoring = true,
    // The baseline harness runs the shell without motion so every settled
    // assert reads settled values; the morph leg opts in explicitly.
    animations = { enabled: false },
    theme,
  ) => {
    mkdirSync(shellConfigRoot, { recursive: true })
    writeFileSync(
      shellConfigPath,
      JSON.stringify({
        version: 2,
        ...(animations ? { animations } : {}),
        fluidGlass: {
          enabled: globalFluidGlassEnabled,
        },
        ...(theme ? { theme } : {}),
        dashPanels: {
          nextOrdinal: 2,
          panels: [{
            id: "dash1",
            displayName,
            enabled,
            edge,
            anchoring,
            fluidGlassEnabled,
            monitorTarget,
            ...(floatingGeometry ? { floatingGeometry } : {}),
          }],
        },
      }),
      { mode: 0o600 },
    )
  }

  const environment = {
    ...process.env,
    AQ_BACKEND: "wayland",
    DBUS_SESSION_BUS_ADDRESS: process.env.DBUS_SESSION_BUS_ADDRESS,
    HOME: home,
    HYPRLAND_INSTANCE_SIGNATURE: undefined,
    WAYLAND_DISPLAY: parentSocket,
    XDG_CACHE_HOME: cacheHome,
    XDG_CONFIG_HOME: configHome,
    XDG_RUNTIME_DIR: runtimeRoot,
    XDG_STATE_HOME: stateHome,
  }
  delete environment.HYPRLAND_INSTANCE_SIGNATURE

  const stdoutPath = join(root, "hyprland.stdout.log")
  const stderrPath = join(root, "hyprland.stderr.log")
  const shellStdoutPath = join(root, "hyprshelld.stdout.log")
  const shellStderrPath = join(root, "hyprshelld.stderr.log")
  const stdoutFd = openSync(stdoutPath, "w", 0o600)
  const stderrFd = openSync(stderrPath, "w", 0o600)
  const shellStdoutFd = openSync(shellStdoutPath, "w", 0o600)
  const shellStderrFd = openSync(shellStderrPath, "w", 0o600)
  let compositor = null
  let shell = null
  let stubShell = null
  const clients = []
  let verifiedNamespace = null
  let shellStopped = false
  let compositorStopped = false

  try {
    compositor = spawn("Hyprland", ["--config", configPath], {
      cwd: root,
      detached: true,
      env: environment,
      stdio: ["ignore", stdoutFd, stderrFd],
    })

    const instance = await poll("nested Hyprland control sockets", () => {
      if (compositor.exitCode !== null || compositor.signalCode !== null) {
        throw new RuntimeSkip("nested Hyprland exited before creating control sockets")
      }
      return discoverInstance(runtimeRoot)
    })

    const nestedDisplay = await poll("nested Wayland display socket", () =>
      discoverWaylandDisplay(runtimeRoot),
    )

    const nestedEnvironment = {
      ...environment,
      HYPRLAND_INSTANCE_SIGNATURE: instance,
      WAYLAND_DISPLAY: nestedDisplay,
    }
    // A command with no shell running must answer and exit — never boot a
    // shell. This is the mechanism Settings relies on to lose its check-then-
    // spawn race safely, and what keeps a curious `hyprshelld status` side-effect
    // free.
    const noShellStatus = run([shellExecutable, "status"], {
      env: nestedEnvironment,
    })
    assert.equal(noShellStatus.status, 3, noShellStatus.stdout)
    assert.equal(
      JSON.parse(noShellStatus.stdout)?.error?.code,
      "shell-not-running",
    )
    assert.equal(
      applicationNameOwned(nestedEnvironment),
      false,
      "a status probe with no shell running booted one",
    )

    shell = spawn(shellExecutable, [], {
      cwd: projectRoot,
      detached: true,
      env: nestedEnvironment,
      stdio: ["ignore", shellStdoutFd, shellStderrFd],
    })
    await poll("the HyprShelld application bus name", () => {
      if (shell.exitCode !== null || shell.signalCode !== null) {
        throw new Error("HyprShelld exited before registering its application bus name")
      }
      return applicationNameOwned(nestedEnvironment)
    })
    const controlIntrospection = run(
      [
        "gdbus",
        "introspect",
        "--session",
        "--dest",
        "io.github.coastlinesec.hyprshelld",
        "--object-path",
        "/io/github/coastlinesec/hyprshelld/Control",
      ],
      { env: nestedEnvironment },
    )
    assert.equal(
      controlIntrospection.status,
      0,
      controlIntrospection.stderr || controlIntrospection.stdout,
    )
    assert.match(
      controlIntrospection.stdout,
      /interface io\.github\.coastlinesec\.hyprshelld\.Control1/,
    )
    for (const method of [
      "Ping",
      "GetStatus",
      "Reload",
      "RestartComponent",
      "Quit",
    ]) {
      assert.match(controlIntrospection.stdout, new RegExp(`\\b${method}\\b`))
    }
    const ping = run([shellExecutable, "ping"], { env: nestedEnvironment })
    assert.equal(ping.status, 0, ping.stderr || ping.stdout)
    assert.equal(JSON.parse(ping.stdout)?.result?.reply, "pong")
    const unknownComponent = run(
      [shellExecutable, "component", "restart", "missing"],
      { env: nestedEnvironment },
    )
    assert.equal(unknownComponent.status, 2, unknownComponent.stderr)
    assert.equal(
      JSON.parse(unknownComponent.stdout)?.error?.code,
      "unknown-component",
    )
    const status = await poll("the HyprShelld primary application", () => {
      if (shell.exitCode !== null || shell.signalCode !== null) {
        throw new Error("HyprShelld exited before becoming reachable")
      }
      const result = run([shellExecutable, "status"], { env: nestedEnvironment })
      if (result.status !== 0) return null
      const parsed = JSON.parse(result.stdout)
      const dash = dashComponent(parsed?.result)
      return parsed?.ok &&
        parsed?.result?.bars?.count > 0 &&
        dash?.desiredConfigurationGeneration >= 2 &&
        dash?.appliedConfigurationGeneration ===
          dash?.desiredConfigurationGeneration &&
        colorsComponent(parsed?.result)?.state === "operational" &&
        themesComponent(parsed?.result)?.state === "operational" &&
        parsed?.result?.colors?.state === "published" &&
        parsed?.result?.theme?.state === "palette" &&
        parsed?.result?.hyprland?.available &&
        parsed?.result?.bars?.outputs?.[0]?.workspace?.available
        ? parsed
        : null
    })

    assert.equal(status.result.running, true)
    const dash = dashComponent(status.result)
    assert.equal(dash.id, "dash")
    assert.equal(dash.kind, "presentation")
    assert.equal(dash.state, "operational")
    assert.equal(dash.restarts, 0)
    assert.equal(dash.lastExitStatus, null)
    assert.equal(dash.lastFailureCode, null)
    // Surfaces always claim readable native styling first, then apply the
    // authoritative palette without depending on child-process timing. A
    // palette becoming ready between those operations can publish another
    // complete generation, so settlement rather than an ordinal is the
    // observable contract.
    assert.ok(dash.desiredConfigurationGeneration >= 2)
    assert.equal(
      dash.appliedConfigurationGeneration,
      dash.desiredConfigurationGeneration,
    )
    assert.equal(dash.protocolVersion, 1)
    assert.equal(dash.nextRestartDelayMs, null)
    assert.deepEqual(colorsComponent(status.result), {
      id: "colors",
      kind: "service",
      state: "operational",
      restarts: 0,
      lastExitStatus: null,
      lastFailureCode: null,
      desiredConfigurationGeneration: 1,
      appliedConfigurationGeneration: 1,
      protocolVersion: 1,
      nextRestartDelayMs: null,
    })
    const themes = themesComponent(status.result)
    assert.equal(themes.id, "themes")
    assert.equal(themes.kind, "service")
    assert.equal(themes.state, "operational")
    assert.equal(themes.restarts, 0)
    assert.ok([1, 2].includes(themes.desiredConfigurationGeneration))
    assert.equal(
      themes.appliedConfigurationGeneration,
      themes.desiredConfigurationGeneration,
    )
    assert.equal(themes.protocolVersion, 2)
    assert.equal(status.result.theme.state, "palette")
    assert.equal(status.result.theme.configured.enabled, true)
    assert.equal(status.result.theme.configured.variant, "dark")
    assert.equal(status.result.theme.presentation.paletteId, "builtin:coastline")
    assert.equal(status.result.theme.presentation.fluidGlassEnabled, false)
    assert.equal(status.result.theme.presentation.fallbackReason, null)
    assert.deepEqual(status.result.theme.configured.applications, {
      ghostty: { mode: "default" },
    })
    assert.equal(status.result.theme.targets[0].id, "ghostty")
    assert.equal(status.result.theme.targets[0].effectiveMode, "default")
    assert.equal(status.result.colors.source.id, "coastline")
    assert.equal(status.result.colors.palette.paletteId, "builtin:coastline")
    assert.equal(status.result.colors.palette.serviceGeneration, 1)
    assert.equal(status.result.colors.darkValid, true)
    assert.equal(status.result.colors.lightValid, true)
    assert.equal(status.result.fluidGlass.configured, false)
    assert.equal(status.result.fluidGlass.phase, "disabled")
    assert.equal(status.result.fluidGlass.desiredTargets, 0)
    assert.deepEqual(status.result.fluidGlass.drawingOutputs, [])
    assert.equal(status.result.configuration.validity, "defaults")
    assert.equal(status.result.bars.count, 1)
    assert.equal(status.result.bars.glass, 0)
    assert.equal(status.result.bars.neutral, 1)
    assert.deepEqual(status.result.bars.panels, [{
      id: "dash1",
      displayName: "Dash Panel",
      enabled: true,
      edge: "top",
      orientation: "horizontal",
      fluidGlassEnabled: true,
      globalFluidGlassEnabled: false,
      fluidGlassEligible: false,
      monitorTarget: {
        mode: "all",
        configuredConnectors: [],
        resolvedConnectors: ["WAYLAND-1"],
        unresolvedConnectors: [],
      },
      floatingGeometry: {
        margins: { top: 8, right: 12, bottom: 8, left: 12 },
        roundness: 18,
      },
      runtimeInstanceIds: ["dash1@WAYLAND-1"],
    }])
    assert.equal(status.result.bars.clock.available, true)
    assert.match(status.result.bars.clock.text, / · /)
    assert.equal(status.result.bars.outputs.length, 1)
    assert.equal(status.result.bars.outputs[0].presentation, "neutral")
    assert.deepEqual(status.result.bars.outputs[0].fluidGlass, {
      panelEnabled: true,
      globalEnabled: false,
      eligible: false,
      targetPublished: false,
      targetId: null,
      pluginAvailable: false,
      protocolCompatible: false,
      rendererReady: false,
      mode: "neutral",
      reason: "global-disabled",
    })
    assert.equal(status.result.bars.outputs[0].workspace.available, true)
    assert.equal(status.result.bars.outputs[0].panelId, "dash1")
    assert.equal(status.result.bars.outputs[0].displayName, "Dash Panel")
    assert.equal(status.result.bars.outputs[0].instanceId, "dash1@WAYLAND-1")
    assert.equal(status.result.bars.outputs[0].connector, "WAYLAND-1")
    assert.equal(
      status.result.bars.outputs[0].namespace,
      "hyprshelld:dash:dash1:WAYLAND-1",
    )
    assert.equal(status.result.hyprland.attachments.length, 1)
    const primaryBarWidth = resolvedMonitorWidth(status.result.bars.outputs[0])
    assertFloatingGeometry(status.result.bars.outputs[0], primaryBarWidth)

    const originalInstance = status.result.bars.outputs[0].instanceId
    const originalNamespace = status.result.bars.outputs[0].namespace
    writeDashPanelConfig(
      "Dash Panel",
      true,
      { mode: "all" },
      undefined,
      true,
      false,
      "top",
      true,
      { enabled: false },
      {
        enabled: false,
        variant: "dark",
        shell: { colors: true, fluidGlass: true },
      },
    )
    const nativeThemeReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(nativeThemeReload.status, 0, nativeThemeReload.stderr)
    const nativeTheme = await poll("native GTK Theme fallback", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.theme?.state === "native" &&
          current?.theme?.presentation?.fallbackReason === "theme-disabled" &&
          current?.bars?.outputs?.[0]?.presentation === "neutral"
        ? current
        : null
    })
    assert.equal(nativeTheme.theme.presentation.paletteId, null)
    assert.equal(nativeTheme.theme.presentation.fluidGlassEnabled, false)
    assert.equal(nativeTheme.bars.outputs[0].instanceId, originalInstance)

    writeDashPanelConfig(
      "Dash Panel",
      true,
      { mode: "all" },
      undefined,
      false,
      false,
    )
    const panelDisableReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      panelDisableReload.status,
      0,
      panelDisableReload.stderr || panelDisableReload.stdout,
    )
    const panelDisabled = await poll(
      "the panel-specific Fluid Glass override to remain neutral",
      () => {
        const current = shellStatus(nestedEnvironment)
        const output = current?.bars?.outputs?.[0]
        return current?.bars?.count === 1 &&
          output?.fluidGlass?.reason === "panel-disabled"
          ? current
          : null
      },
    )
    assert.equal(panelDisabled.fluidGlass.desiredTargets, 0)
    assert.equal(panelDisabled.bars.outputs[0].instanceId, originalInstance)
    assert.equal(panelDisabled.bars.outputs[0].namespace, originalNamespace)
    assert.equal(panelDisabled.bars.outputs[0].fluidGlass.targetId, null)
    assertFloatingGeometry(panelDisabled.bars.outputs[0], primaryBarWidth)

    writeDashPanelConfig(
      "Dash Panel",
      true,
      { mode: "all" },
      undefined,
      true,
      true,
    )
    const unavailablePluginReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      unavailablePluginReload.status,
      0,
      unavailablePluginReload.stderr || unavailablePluginReload.stdout,
    )
    const unavailablePlugin = await poll(
      "the globally and per-panel enabled target to fail safely without a plugin",
      () => {
        const current = shellStatus(nestedEnvironment)
        const output = current?.bars?.outputs?.[0]
        return current?.fluidGlass?.desiredTargets === 1 &&
          output?.fluidGlass?.reason === "plugin-unavailable" &&
          output?.presentation === "neutral"
          ? current
          : null
      },
    )
    assert.equal(unavailablePlugin.bars.outputs[0].fluidGlass.targetPublished, true)
    assert.equal(
      unavailablePlugin.bars.outputs[0].fluidGlass.targetId,
      "dash-dash1-WAYLAND-1",
    )

    writeDashPanelConfig(
      "Dash Panel",
      true,
      { mode: "all" },
      undefined,
      false,
      true,
    )
    const enabledGlobalPanelDisable = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      enabledGlobalPanelDisable.status,
      0,
      enabledGlobalPanelDisable.stderr || enabledGlobalPanelDisable.stdout,
    )
    const retiredUnavailableTarget = await poll(
      "the panel-disabled target to retire while global Fluid Glass stays enabled",
      () => {
        const current = shellStatus(nestedEnvironment)
        return current?.fluidGlass?.desiredTargets === 0 &&
          current?.bars?.outputs?.[0]?.fluidGlass?.reason === "panel-disabled"
          ? current
          : null
      },
    )
    assert.equal(retiredUnavailableTarget.bars.count, 1)
    assert.equal(retiredUnavailableTarget.bars.outputs[0].instanceId, originalInstance)

    writeDashPanelConfig("Development Panel", true)
    const renameReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(renameReload.status, 0, renameReload.stderr || renameReload.stdout)
    const renamed = await poll("the Dash Panel display name to reload", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.outputs?.[0]?.displayName === "Development Panel"
        ? current
        : null
    })
    assert.equal(renamed.configuration.validity, "valid")
    assert.equal(renamed.bars.panels[0].displayName, "Development Panel")
    assert.equal(renamed.bars.outputs[0].instanceId, "dash1@WAYLAND-1")
    assert.equal(
      renamed.bars.outputs[0].namespace,
      "hyprshelld:dash:dash1:WAYLAND-1",
    )

    const asymmetricFloatingGeometry = {
      margins: { top: 3, right: 21, bottom: 9, left: 7 },
      roundness: 6,
    }
    writeDashPanelConfig(
      "Development Panel",
      true,
      { mode: "all" },
      asymmetricFloatingGeometry,
    )
    const geometryReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      geometryReload.status,
      0,
      geometryReload.stderr || geometryReload.stdout,
    )
    const customGeometry = await poll(
      "custom asymmetric floating geometry to apply",
      () => {
        const current = shellStatus(nestedEnvironment)
        const output = current?.bars?.outputs?.[0]
        return output?.geometry?.margins?.left === 7 &&
          output.geometry.margins.right === 21 &&
          output.geometry.cornerRadii.topLeft === 6
          ? current
          : null
      },
    )
    assert.deepEqual(
      customGeometry.bars.panels[0].floatingGeometry,
      asymmetricFloatingGeometry,
    )
    assert.deepEqual(
      customGeometry.bars.outputs[0].resolvedFloatingGeometry.geometry
        .monitorRect,
      { x: 7, y: 3, width: primaryBarWidth - 28, height: 44 },
    )
    assert.equal(customGeometry.bars.outputs[0].geometry.reservedExtent, 56)
    assert.equal(customGeometry.bars.outputs[0].transition.exclusiveZone, 56)

    writeDashPanelConfig(
      "Development Panel",
      true,
      { mode: "all" },
      { margins: { left: -1 } },
    )
    const invalidGeometryReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      invalidGeometryReload.status,
      0,
      invalidGeometryReload.stderr || invalidGeometryReload.stdout,
    )
    const rejectedGeometry = await poll(
      "invalid floating geometry to preserve the running geometry",
      () => {
        const current = shellStatus(nestedEnvironment)
        return current?.configuration?.validity === "invalid" &&
          current?.bars?.outputs?.[0]?.geometry?.margins?.left === 7
          ? current
          : null
      },
    )
    assert.deepEqual(
      rejectedGeometry.bars.panels[0].floatingGeometry,
      asymmetricFloatingGeometry,
    )

    writeDashPanelConfig("Development Panel", true)
    const restoreGeometry = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      restoreGeometry.status,
      0,
      restoreGeometry.stderr || restoreGeometry.stdout,
    )
    await poll("default floating geometry to return", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.outputs?.[0]?.geometry?.margins?.left === 12
        ? current
        : null
    })

    writeDashPanelConfig("Development Panel", false)
    const disableReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      disableReload.status,
      0,
      disableReload.stderr || disableReload.stdout,
    )
    const disabled = await poll("the disabled Dash Panel to retire", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.count === 0 &&
        current?.bars?.panels?.[0]?.enabled === false
        ? current
        : null
    })
    assert.equal(disabled.fluidGlass.desiredTargets, 0)

    writeDashPanelConfig("Development Panel", true)
    const enableReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      enableReload.status,
      0,
      enableReload.stderr || enableReload.stdout,
    )
    const reenabled = await poll("the Dash Panel to return", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.count === 1 &&
        current?.bars?.outputs?.[0]?.instanceId === "dash1@WAYLAND-1"
        ? current
        : null
    })
    assert.equal(reenabled.bars.outputs[0].displayName, "Development Panel")
    assertFloatingGeometry(reenabled.bars.outputs[0], primaryBarWidth)

    const firstClient = spawn("gjs", ["-m", clientPath, "one"], {
      cwd: root,
      detached: true,
      env: nestedEnvironment,
      stdio: "ignore",
    })
    clients.push(firstClient)
    await poll("the first nested test client", () => {
      if (firstClient.exitCode !== null || firstClient.signalCode !== null) {
        throw new Error("first nested test client exited")
      }
      const active = nestedJson(environment, instance, "activewindow")
      return active?.title === "HyprShelld runtime one" ? active : null
    })

    const maximize = nestedCommand(
      environment,
      instance,
      ["dispatch", "fullscreenstate", "1", "1"],
    )
    assert.equal(maximize.status, 0, maximize.stderr || maximize.stdout)
    const attached = await poll("the active bar to attach", () => {
      const current = shellStatus(nestedEnvironment)
      const output = current?.bars?.outputs?.find(
        ({ connector }) => connector === "WAYLAND-1",
      )
      return output?.attachment === "attached" ? current : null
    })
    assertAttachedGeometry(attached.bars.outputs[0], primaryBarWidth)
    assert.equal(attached.hyprland.attachments[0].activeWorkspaceId, 1)
    await poll("the attached exclusive zone to reach Hyprland", () =>
      nestedJson(environment, instance, "monitors")[0].reserved[1] === 44
        ? true
        : null
    )

    const restoredFloatingGeometry = {
      margins: { top: 5, right: 18, bottom: 11, left: 6 },
      roundness: 9,
    }
    writeDashPanelConfig(
      "Development Panel",
      true,
      { mode: "all" },
      restoredFloatingGeometry,
    )
    const attachedGeometryReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      attachedGeometryReload.status,
      0,
      attachedGeometryReload.stderr || attachedGeometryReload.stdout,
    )
    const attachedAfterReload = await poll(
      "attached geometry to remain fixed after floating settings reload",
      () => {
        const current = shellStatus(nestedEnvironment)
        return current?.bars?.outputs?.[0]?.attachment === "attached" &&
          current?.bars?.panels?.[0]?.floatingGeometry?.roundness === 9
          ? current
          : null
      },
    )
    assertAttachedGeometry(attachedAfterReload.bars.outputs[0], primaryBarWidth)

    const workspaceChange = nestedCommand(
      environment,
      instance,
      ["dispatch", "workspace", "2"],
    )
    assert.equal(
      workspaceChange.status,
      0,
      workspaceChange.stderr || workspaceChange.stdout,
    )
    await poll("Hyprland to activate workspace 2", () => {
      const monitors = nestedJson(environment, instance, "monitors")
      return monitors[0]?.activeWorkspace?.id === 2 ? monitors : null
    })
    await poll("the bar workspace item to refresh", () => {
      const result = run([shellExecutable, "status"], {
        env: nestedEnvironment,
      })
      if (result.status !== 0) return null
      const current = JSON.parse(result.stdout)?.result
      return current?.bars?.outputs?.[0]?.workspace?.id === 2 &&
        current?.bars?.outputs?.[0]?.attachment === "floating"
        ? current
        : null
    })
    const inactive = shellStatus(nestedEnvironment)
    assert.deepEqual(inactive.bars.outputs[0].geometry, {
      edge: "top",
      orientation: "horizontal",
      anchors: ["top", "left", "right"],
      margins: restoredFloatingGeometry.margins,
      thickness: 44,
      primarySpan: primaryBarWidth,
      visibleSpan: primaryBarWidth - 24,
      reservedExtent: 60,
      envelopeExtent: 60,
      monitorRect: {
        x: 6,
        y: 5,
        width: primaryBarWidth - 24,
        height: 44,
      },
      surfaceRect: {
        x: 6,
        y: 5,
        width: primaryBarWidth - 24,
        height: 44,
      },
      cornerRadii: {
        topLeft: 9,
        topRight: 9,
        bottomRight: 9,
        bottomLeft: 9,
      },
      fluidGlassShape: "rounded-rect",
    })
    await poll("the floating exclusive zone to reach Hyprland", () =>
      nestedJson(environment, instance, "monitors")[0].reserved[1] === 60
        ? true
        : null
    )

    const returnToMaximized = nestedCommand(
      environment,
      instance,
      ["dispatch", "workspace", "1"],
    )
    assert.equal(
      returnToMaximized.status,
      0,
      returnToMaximized.stderr || returnToMaximized.stdout,
    )
    await poll("the maximized workspace to reattach its bar", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.outputs?.[0]?.attachment === "attached"
        ? current
        : null
    })

    const restore = nestedCommand(
      environment,
      instance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    assert.equal(restore.status, 0, restore.stderr || restore.stdout)
    const restored = await poll("the restored bar to float", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.outputs?.[0]?.attachment === "floating"
        ? current
        : null
    })

    // Anchoring off: the compositor still reports a maximized attachment,
    // and the panel must decline it and hold its floating placement.
    writeDashPanelConfig(
      "Development Panel",
      true,
      { mode: "all" },
      restoredFloatingGeometry,
      true,
      false,
      "top",
      false,
    )
    const anchoringOffReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      anchoringOffReload.status,
      0,
      anchoringOffReload.stderr || anchoringOffReload.stdout,
    )
    const remaximize = nestedCommand(
      environment,
      instance,
      ["dispatch", "fullscreenstate", "1", "1"],
    )
    assert.equal(remaximize.status, 0, remaximize.stderr || remaximize.stdout)
    const declined = await poll(
      "the unanchored bar to decline a maximized attachment",
      () => {
        const current = shellStatus(nestedEnvironment)
        const reported = current?.hyprland?.attachments?.find(
          ({ monitor }) => monitor === "WAYLAND-1",
        )
        return reported?.attachment === "attached" &&
          current?.bars?.outputs?.[0]?.attachment === "floating"
          ? current
          : null
      },
    )
    // Floating while the reason still says maximized is the decline
    // signature: the panel reports the compositor's reality it refused.
    const declinedOutput = declined.bars.outputs[0]
    assert.equal(declinedOutput.attachment, "floating")
    assert.equal(
      declinedOutput.attachmentReason,
      "active-workspace-maximized",
    )
    assert.equal(declinedOutput.workspaceState, "maximized")
    assert.deepEqual(declinedOutput.geometry.monitorRect, {
      x: 6,
      y: 5,
      width: primaryBarWidth - 24,
      height: 44,
    })
    assert.equal(declinedOutput.geometry.cornerRadii.topLeft, 9)
    // The 1-second workspace tick re-applies attachment continuously; hold
    // through two of them so a gate missing from the tick path cannot
    // sneak past a lucky early sample.
    await new Promise((resolve) => setTimeout(resolve, 2200))
    const held = shellStatus(nestedEnvironment)
    assert.equal(held.bars.outputs[0].attachment, "floating")
    assert.equal(
      held.bars.outputs[0].attachmentReason,
      "active-workspace-maximized",
    )

    // Re-enabling anchoring with the window still maximized must attach
    // immediately from the reload alone: the live-toggle re-apply path.
    writeDashPanelConfig(
      "Development Panel",
      true,
      { mode: "all" },
      restoredFloatingGeometry,
    )
    const anchoringOnReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      anchoringOnReload.status,
      0,
      anchoringOnReload.stderr || anchoringOnReload.stdout,
    )
    const reanchored = await poll(
      "the re-anchored bar to attach without a workspace event",
      () => {
        const current = shellStatus(nestedEnvironment)
        return current?.bars?.outputs?.[0]?.attachment === "attached"
          ? current
          : null
      },
    )
    assertAttachedGeometry(reanchored.bars.outputs[0], primaryBarWidth)
    const releaseAnchoring = nestedCommand(
      environment,
      instance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    assert.equal(
      releaseAnchoring.status,
      0,
      releaseAnchoring.stderr || releaseAnchoring.stdout,
    )
    await poll("the anchoring leg to settle floating", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.outputs?.[0]?.attachment === "floating"
        ? current
        : null
    })

    // Attachment motion: with a full-length morph configured, `hyprshelld status`
    // must catch the panel in flight — transition.current diverging from
    // transition.destination — before both settle equal at the attached
    // rectangle. The morph is retried because a slow status spawn can
    // legitimately miss a window.
    writeDashPanelConfig(
      "Development Panel",
      true,
      { mode: "all" },
      restoredFloatingGeometry,
      true,
      false,
      "top",
      true,
      { enabled: true, durationMs: 1000 },
    )
    const morphReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(morphReload.status, 0, morphReload.stderr || morphReload.stdout)
    let sawMorphing = null
    for (let attempt = 0; attempt < 3 && !sawMorphing; attempt += 1) {
      const enter = nestedCommand(
        environment,
        instance,
        ["dispatch", "fullscreenstate", "1", "1"],
      )
      assert.equal(enter.status, 0, enter.stderr || enter.stdout)
      const deadline = Date.now() + 4000
      while (Date.now() < deadline) {
        const current = shellStatus(nestedEnvironment)
        const transition = current?.bars?.outputs?.[0]?.transition
        if (
          transition?.state === "morphing" &&
          transition?.current &&
          transition?.destination &&
          JSON.stringify(transition.current.rect) !==
            JSON.stringify(transition.destination.rect)
        ) {
          sawMorphing = current
          break
        }
        if (current?.bars?.outputs?.[0]?.attachment === "attached" &&
            transition?.state === "settled") {
          break
        }
      }
      if (!sawMorphing) {
        const leave = nestedCommand(
          environment,
          instance,
          ["dispatch", "fullscreenstate", "0", "0"],
        )
        assert.equal(leave.status, 0, leave.stderr || leave.stdout)
        await poll("the morph probe to reset floating", () => {
          const current = shellStatus(nestedEnvironment)
          return current?.bars?.outputs?.[0]?.attachment === "floating"
            ? current
            : null
        })
      }
    }
    assert.ok(
      sawMorphing,
      "the panel was never observed morphing between rectangles",
    )
    const settledAfterMorph = await poll(
      "the morph to settle at the attached rectangle",
      () => {
        const current = shellStatus(nestedEnvironment)
        const transition = current?.bars?.outputs?.[0]?.transition
        return current?.bars?.outputs?.[0]?.attachment === "attached" &&
          transition?.state === "settled" &&
          transition?.current &&
          transition?.destination &&
          JSON.stringify(transition.current.rect) ===
            JSON.stringify(transition.destination.rect)
          ? current
          : null
      },
    )
    assertAttachedGeometry(settledAfterMorph.bars.outputs[0], primaryBarWidth)
    const morphExit = nestedCommand(
      environment,
      instance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    assert.equal(morphExit.status, 0, morphExit.stderr || morphExit.stdout)
    await poll("the morph leg to settle floating", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.outputs?.[0]?.attachment === "floating" &&
        current?.bars?.outputs?.[0]?.transition?.state === "settled"
        ? current
        : null
    })
    // Back to the default cadence for the legs that follow.
    writeDashPanelConfig(
      "Development Panel",
      true,
      { mode: "all" },
      restoredFloatingGeometry,
    )
    const morphRestore = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      morphRestore.status,
      0,
      morphRestore.stderr || morphRestore.stdout,
    )
    assert.equal(restored.bars.outputs[0].geometry.margins.left, 6)
    assert.equal(restored.bars.outputs[0].geometry.margins.right, 18)
    assert.equal(restored.bars.outputs[0].geometry.cornerRadii.topLeft, 9)

    const fullscreen = nestedCommand(
      environment,
      instance,
      ["dispatch", "fullscreenstate", "2", "2"],
    )
    assert.equal(fullscreen.status, 0, fullscreen.stderr || fullscreen.stdout)
    await poll("fullscreen mode 2 to destroy the visible panel", () => {
      const current = shellStatus(nestedEnvironment)
      const client = nestedJson(environment, instance, "clients").find(
        ({ title }) => title === "HyprShelld runtime one",
      )
      return client?.fullscreen === 2 &&
        current?.bars?.hidden === 1 &&
        current?.bars?.outputs?.[0]?.workspaceState === "fullscreen" &&
        current?.bars?.outputs?.[0]?.visibility?.state === "hidden" &&
        current?.bars?.outputs?.[0]?.visibility?.mapped === false &&
        current?.bars?.outputs?.[0]?.visibility?.input === "absent" &&
        current?.bars?.outputs?.[0]?.visibility?.exclusiveZone === 0 &&
        current?.bars?.outputs?.[0]?.presentation === "hidden"
        ? current
        : null
    })
    const hiddenLayers = nestedJson(environment, instance, "layers")
    assert.equal(
      collectStrings(hiddenLayers).includes(originalNamespace),
      false,
      "hidden fullscreen panel retained a mapped layer namespace",
    )
    const unfullscreen = nestedCommand(
      environment,
      instance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    assert.equal(
      unfullscreen.status,
      0,
      unfullscreen.stderr || unfullscreen.stdout,
    )
    await poll("fullscreen exit to recreate the floating panel", () => {
      const current = shellStatus(nestedEnvironment)
      const output = current?.bars?.outputs?.[0]
      return output?.workspaceState === "normal" &&
        output?.visibility?.state === "visible" &&
        output?.visibility?.mapped === true &&
        output?.visibility?.input === "active" &&
        output?.visibility?.exclusiveZone === 60
        ? current
        : null
    })

    const monitorState = nestedJson(
      environment,
      instance,
      "monitors",
    ).find(({ name }) => name === "WAYLAND-1")
    const monitorHeight = monitorState.height
    const edgeExpectations = {
      bottom: {
        orientation: "horizontal",
        anchors: ["bottom", "left", "right"],
        reservedExtent: 60,
        monitorRect: {
          x: 12,
          y: monitorHeight - 52,
          width: primaryBarWidth - 24,
          height: 44,
        },
        surfaceRect: {
          x: 12,
          y: 8,
          width: primaryBarWidth - 24,
          height: 44,
        },
      },
      left: {
        orientation: "vertical",
        anchors: ["left", "top", "bottom"],
        reservedExtent: 68,
        monitorRect: {
          x: 12,
          y: 8,
          width: 44,
          height: monitorHeight - 16,
        },
        surfaceRect: {
          x: 12,
          y: 8,
          width: 44,
          height: monitorHeight - 16,
        },
      },
      right: {
        orientation: "vertical",
        anchors: ["right", "top", "bottom"],
        reservedExtent: 68,
        monitorRect: {
          x: primaryBarWidth - 56,
          y: 8,
          width: 44,
          height: monitorHeight - 16,
        },
        surfaceRect: {
          x: 12,
          y: 8,
          width: 44,
          height: monitorHeight - 16,
        },
      },
      top: {
        orientation: "horizontal",
        anchors: ["top", "left", "right"],
        reservedExtent: 60,
        monitorRect: {
          x: 12,
          y: 8,
          width: primaryBarWidth - 24,
          height: 44,
        },
        surfaceRect: {
          x: 12,
          y: 8,
          width: primaryBarWidth - 24,
          height: 44,
        },
      },
    }
    for (const edge of ["bottom", "left", "right", "top"]) {
      writeDashPanelConfig(
        "Development Panel",
        true,
        { mode: "all" },
        undefined,
        true,
        false,
        edge,
      )
      const edgeReload = run([shellExecutable, "reload"], {
        env: nestedEnvironment,
      })
      assert.equal(
        edgeReload.status,
        0,
        edgeReload.stderr || edgeReload.stdout,
      )
      const expected = edgeExpectations[edge]
      const placed = await poll(`${edge} edge recreation`, () => {
        const current = shellStatus(nestedEnvironment)
        const output = current?.bars?.outputs?.[0]
        // Wait for the geometry itself, not for a transition state. The
        // compositor owns the motion now, so the shell reports "settled" from
        // the first frame and that guard would let this return before the
        // recreated panel has reached its new edge.
        return current?.bars?.count === 1 &&
          output?.edge === edge &&
          output?.recreation === "settled" &&
          output?.geometry?.monitorRect?.y === expected.monitorRect.y &&
          output?.geometry?.monitorRect?.x === expected.monitorRect.x
          ? current
          : null
      })
      const output = placed.bars.outputs[0]
      assert.equal(placed.bars.panels[0].edge, edge)
      assert.equal(
        placed.bars.panels[0].orientation,
        expected.orientation,
      )
      assert.equal(output.instanceId, originalInstance)
      assert.equal(output.namespace, originalNamespace)
      assert.equal(output.orientation, expected.orientation)
      assert.deepEqual(output.geometry.anchors, expected.anchors)
      assert.equal(output.geometry.thickness, 44)
      assert.equal(
        output.geometry.reservedExtent,
        expected.reservedExtent,
      )
      assert.deepEqual(output.geometry.monitorRect, expected.monitorRect)
      assert.deepEqual(output.geometry.surfaceRect, expected.surfaceRect)
      assert.equal(
        output.transition.exclusiveZone,
        expected.reservedExtent,
      )
      assert.equal(
        output.transition.envelopeExtent,
        expected.reservedExtent,
      )
      assertLayerEnvelope(
        environment,
        instance,
        output.namespace,
        expected.orientation,
        expected.reservedExtent,
        `${edge} floating`,
      )

      const attachAtEdge = nestedCommand(
        environment,
        instance,
        ["dispatch", "fullscreenstate", "1", "1"],
      )
      assert.equal(
        attachAtEdge.status,
        0,
        attachAtEdge.stderr || attachAtEdge.stdout,
      )
      const attachedAtEdge = await poll(`${edge} maximized attachment`, () => {
        const current = shellStatus(nestedEnvironment)
        const attached = current?.bars?.outputs?.[0]
        return attached?.edge === edge &&
          attached?.attachment === "attached" &&
          attached?.transition?.exclusiveZone === 44 &&
          attached?.transition?.envelopeExtent === 44
          ? current
          : null
      })
      assertLayerEnvelope(
        environment,
        instance,
        attachedAtEdge.bars.outputs[0].namespace,
        expected.orientation,
        44,
        `${edge} attached`,
      )
      const restoreAtEdge = nestedCommand(
        environment,
        instance,
        ["dispatch", "fullscreenstate", "0", "0"],
      )
      assert.equal(
        restoreAtEdge.status,
        0,
        restoreAtEdge.stderr || restoreAtEdge.stdout,
      )
      await poll(`${edge} maximize restore`, () => {
        const current = shellStatus(nestedEnvironment)
        const restored = current?.bars?.outputs?.[0]
        return restored?.edge === edge &&
          restored?.attachment === "floating" &&
          restored?.transition?.envelopeExtent === expected.reservedExtent
          ? current
          : null
      })

      const hideAtEdge = nestedCommand(
        environment,
        instance,
        ["dispatch", "fullscreenstate", "2", "2"],
      )
      assert.equal(
        hideAtEdge.status,
        0,
        hideAtEdge.stderr || hideAtEdge.stdout,
      )
      await poll(`${edge} fullscreen hide cleanup`, () => {
        const current = shellStatus(nestedEnvironment)
        const hidden = current?.bars?.outputs?.[0]
        return hidden?.edge === edge &&
          hidden?.visibility?.state === "hidden" &&
          hidden?.visibility?.mapped === false &&
          hidden?.visibility?.input === "absent" &&
          hidden?.visibility?.exclusiveZone === 0
          ? current
          : null
      })
      assert.equal(
        collectStrings(
          nestedJson(environment, instance, "layers"),
        ).includes(originalNamespace),
        false,
        `${edge} fullscreen hide retained a layer namespace`,
      )
      const revealAtEdge = nestedCommand(
        environment,
        instance,
        ["dispatch", "fullscreenstate", "0", "0"],
      )
      assert.equal(
        revealAtEdge.status,
        0,
        revealAtEdge.stderr || revealAtEdge.stdout,
      )
      const revealedAtEdge = await poll(`${edge} fullscreen reveal`, () => {
        const current = shellStatus(nestedEnvironment)
        const revealed = current?.bars?.outputs?.[0]
        return revealed?.edge === edge &&
          revealed?.visibility?.state === "visible" &&
          revealed?.visibility?.mapped === true &&
          revealed?.visibility?.input === "active" &&
          revealed?.visibility?.exclusiveZone === expected.reservedExtent
          ? current
          : null
      })
      assertLayerEnvelope(
        environment,
        instance,
        revealedAtEdge.bars.outputs[0].namespace,
        expected.orientation,
        expected.reservedExtent,
        `${edge} revealed`,
      )
    }

    writeDashPanelConfig(
      "Development Panel",
      true,
      { mode: "all" },
      undefined,
      true,
      false,
      "upper",
    )
    const invalidEdgeReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      invalidEdgeReload.status,
      0,
      invalidEdgeReload.stderr || invalidEdgeReload.stdout,
    )
    await poll("invalid edge reload to preserve top placement", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.configuration?.validity === "invalid" &&
        current?.bars?.outputs?.[0]?.edge === "top"
        ? current
        : null
    })
    writeDashPanelConfig("Development Panel", true)
    const validTopReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      validTopReload.status,
      0,
      validTopReload.stderr || validTopReload.stdout,
    )
    await poll("valid top placement after rejected reload", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.configuration?.validity === "valid" &&
        current?.bars?.outputs?.[0]?.edge === "top"
        ? current
        : null
    })

    const createOutput = nestedCommand(
      environment,
      instance,
      ["output", "create", "headless", "HyprShelld-SECOND"],
    )
    assert.equal(createOutput.status, 0, createOutput.stderr || createOutput.stdout)
    const secondMonitor = await poll("the second headless output", () => {
      const monitors = nestedJson(environment, instance, "monitors")
      return monitors.find(({ name }) => name !== "WAYLAND-1") ?? null
    })
    const secondConnector = secondMonitor.name
    const configureOutput = nestedCommand(
      environment,
      instance,
      [
        "keyword",
        "monitor",
        `${secondConnector},1024x768@60,1280x0,1`,
      ],
    )
    assert.equal(
      configureOutput.status,
      0,
      configureOutput.stderr || configureOutput.stdout,
    )
    await poll("the second independent bar", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.count === 2 ? current : null
    })
    const allTargets = shellStatus(nestedEnvironment)
    assert.deepEqual(
      allTargets.bars.panels[0].monitorTarget,
      {
        mode: "all",
        configuredConnectors: [],
        resolvedConnectors: [secondConnector, "WAYLAND-1"].sort(),
        unresolvedConnectors: [],
      },
    )

    writeDashPanelConfig("Development Panel", true, {
      mode: "selected",
      connectors: [],
    })
    const invalidTargetReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      invalidTargetReload.status,
      0,
      invalidTargetReload.stderr || invalidTargetReload.stdout,
    )
    const rejectedTarget = await poll(
      "invalid selected targeting to be rejected",
      () => {
        const current = shellStatus(nestedEnvironment)
        return current?.configuration?.validity === "invalid" &&
          current?.bars?.count === 2 &&
          current?.bars?.panels?.[0]?.monitorTarget?.mode === "all"
          ? current
          : null
      },
    )
    assert.deepEqual(
      rejectedTarget.bars.panels[0].runtimeInstanceIds,
      allTargets.bars.panels[0].runtimeInstanceIds,
    )

    writeDashPanelConfig("Development Panel", true, {
      mode: "selected",
      connectors: [secondConnector],
    })
    const selectSecond = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(selectSecond.status, 0, selectSecond.stderr || selectSecond.stdout)
    const selectedSecond = await poll(
      "only the selected second output to retain its panel",
      () => {
        const current = shellStatus(nestedEnvironment)
        return current?.bars?.count === 1 &&
          current?.bars?.outputs?.[0]?.connector === secondConnector
          ? current
          : null
      },
    )
    assert.deepEqual(selectedSecond.bars.panels[0].monitorTarget, {
      mode: "selected",
      configuredConnectors: [secondConnector],
      resolvedConnectors: [secondConnector],
      unresolvedConnectors: [],
    })
    assert.deepEqual(
      selectedSecond.bars.panels[0].runtimeInstanceIds,
      [`dash1@${secondConnector}`],
    )

    writeDashPanelConfig("Development Panel", false, {
      mode: "selected",
      connectors: [secondConnector],
    })
    const disableSelected = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      disableSelected.status,
      0,
      disableSelected.stderr || disableSelected.stdout,
    )
    await poll("the disabled selected panel to retire", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.count === 0 &&
        current?.bars?.panels?.[0]?.enabled === false &&
        current?.bars?.panels?.[0]?.monitorTarget
          ?.resolvedConnectors?.[0] === secondConnector
        ? current
        : null
    })

    writeDashPanelConfig("Development Panel", true, {
      mode: "selected",
      connectors: [secondConnector],
    })
    const reenableSelected = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      reenableSelected.status,
      0,
      reenableSelected.stderr || reenableSelected.stdout,
    )
    const reenabledSelected = await poll(
      "the re-enabled selected panel instance",
      () => {
        const current = shellStatus(nestedEnvironment)
        return current?.bars?.count === 1 &&
          current?.bars?.outputs?.[0]?.instanceId ===
            `dash1@${secondConnector}`
          ? current
          : null
      },
    )
    assert.deepEqual(
      reenabledSelected.bars.panels[0].runtimeInstanceIds,
      [`dash1@${secondConnector}`],
    )

    const disconnectSelected = nestedCommand(
      environment,
      instance,
      ["output", "remove", secondConnector],
    )
    assert.equal(
      disconnectSelected.status,
      0,
      disconnectSelected.stderr || disconnectSelected.stdout,
    )
    const unresolvedSelected = await poll(
      "the disconnected selection to remain configured without fallback",
      () => {
        const current = shellStatus(nestedEnvironment)
        return current?.bars?.count === 0 &&
          current?.bars?.panels?.[0]?.monitorTarget
            ?.unresolvedConnectors?.[0] === secondConnector
          ? current
          : null
      },
    )
    assert.deepEqual(unresolvedSelected.bars.panels[0], {
      id: "dash1",
      displayName: "Development Panel",
      enabled: true,
      edge: "top",
      orientation: "horizontal",
      fluidGlassEnabled: true,
      globalFluidGlassEnabled: false,
      fluidGlassEligible: false,
      monitorTarget: {
        mode: "selected",
        configuredConnectors: [secondConnector],
        resolvedConnectors: [],
        unresolvedConnectors: [secondConnector],
      },
      floatingGeometry: {
        margins: { top: 8, right: 12, bottom: 8, left: 12 },
        roundness: 18,
      },
      runtimeInstanceIds: [],
    })

    const reconnectSelected = nestedCommand(
      environment,
      instance,
      ["output", "create", "headless", secondConnector],
    )
    assert.equal(
      reconnectSelected.status,
      0,
      reconnectSelected.stderr || reconnectSelected.stdout,
    )
    await poll("the selected output connector to return", () => {
      const monitors = nestedJson(environment, instance, "monitors")
      return monitors.find(({ name }) => name === secondConnector) ?? null
    })
    const reconfigureSelected = nestedCommand(
      environment,
      instance,
      [
        "keyword",
        "monitor",
        `${secondConnector},1024x768@60,1280x0,1`,
      ],
    )
    assert.equal(
      reconfigureSelected.status,
      0,
      reconfigureSelected.stderr || reconfigureSelected.stdout,
    )
    const reconnectedSelected = await poll(
      "the selected connector instance to return",
      () => {
        const current = shellStatus(nestedEnvironment)
        return current?.bars?.count === 1 &&
          current?.bars?.outputs?.[0]?.instanceId ===
            `dash1@${secondConnector}`
          ? current
          : null
      },
    )
    assert.deepEqual(
      reconnectedSelected.bars.panels[0].runtimeInstanceIds,
      [`dash1@${secondConnector}`],
    )

    writeDashPanelConfig("Development Panel", true)
    const restoreAll = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(restoreAll.status, 0, restoreAll.stderr || restoreAll.stdout)
    await poll("all-monitor targeting to restore the primary panel", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.count === 2 &&
        current?.bars?.outputs?.some(
          ({ connector }) => connector === "WAYLAND-1",
        ) &&
        current?.bars?.outputs?.some(
          ({ connector }) => connector === secondConnector,
        )
        ? current
        : null
    })

    const focusPrimary = nestedCommand(
      environment,
      instance,
      ["dispatch", "focusmonitor", "WAYLAND-1"],
    )
    assert.equal(
      focusPrimary.status,
      0,
      focusPrimary.stderr || focusPrimary.stdout,
    )
    const primaryWorkspace = nestedCommand(
      environment,
      instance,
      ["dispatch", "workspace", "1"],
    )
    assert.equal(
      primaryWorkspace.status,
      0,
      primaryWorkspace.stderr || primaryWorkspace.stdout,
    )
    await poll("the first client to be active on the primary output", () => {
      const active = nestedJson(environment, instance, "activewindow")
      return active?.title === "HyprShelld runtime one" ? active : null
    })
    const maximizePrimary = nestedCommand(
      environment,
      instance,
      ["dispatch", "fullscreenstate", "1", "1"],
    )
    assert.equal(
      maximizePrimary.status,
      0,
      maximizePrimary.stderr || maximizePrimary.stdout,
    )
    const independent = await poll("only the primary bar to attach", () => {
      const current = shellStatus(nestedEnvironment)
      const byConnector = new Map(
        current?.bars?.outputs?.map((output) => [output.connector, output]),
      )
      if (byConnector.get("WAYLAND-1")?.attachment === "attached" &&
        [...byConnector.values()].filter(
          ({ connector }) => connector !== "WAYLAND-1",
        ).every(({ attachment }) => attachment === "floating")
      ) {
        return current
      }
      return null
    })
    const primaryOutput = independent.bars.outputs.find(
      ({ connector }) => connector === "WAYLAND-1",
    )
    const syntheticOutput = independent.bars.outputs.find(
      ({ connector }) => connector !== "WAYLAND-1",
    )
    assertAttachedGeometry(
      primaryOutput,
      resolvedMonitorWidth(primaryOutput),
    )
    assertFloatingGeometry(
      syntheticOutput,
      resolvedMonitorWidth(syntheticOutput),
    )

    const removeOutput = nestedCommand(
      environment,
      instance,
      ["output", "remove", secondConnector],
    )
    assert.equal(removeOutput.status, 0, removeOutput.stderr || removeOutput.stdout)
    await poll("the removed monitor bar to be destroyed", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.count === 1 &&
        current.bars.outputs[0].connector === "WAYLAND-1"
        ? current
        : null
    })
    const restoreAfterHotplug = nestedCommand(
      environment,
      instance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    assert.equal(
      restoreAfterHotplug.status,
      0,
      restoreAfterHotplug.stderr || restoreAfterHotplug.stdout,
    )
    await poll("the remaining bar to float after restore", () => {
      const current = shellStatus(nestedEnvironment)
      return current?.bars?.outputs?.[0]?.attachment === "floating"
        ? current
        : null
    })

    const layers = await poll("the HyprShelld bar layer namespace", () => {
      const result = nestedCommand(environment, instance, ["-j", "layers"])
      if (result.status !== 0) {
        throw new Error(result.stderr || result.stdout || "hyprctl layers failed")
      }
      const parsed = JSON.parse(result.stdout)
      const namespace = collectStrings(parsed).find((value) =>
        value.startsWith("hyprshelld:dash:"),
      )
      if (!namespace) {
        throw new Error(`namespace absent from ${result.stdout.slice(0, 1_000)}`)
      }
      return { parsed, namespace }
    })
    assert.equal(layers.namespace, "hyprshelld:dash:dash1:WAYLAND-1")

    // Colors is a second supervised process with no GTK ownership. Killing it
    // must preserve both the control plane and the existing Dash surface, then
    // republish the same complete palette without changing its generation.
    const colorsBefore = colorsProcessIds(nestedEnvironment)
    const surfacesAcrossColorsRestart = surfacesProcessIds(nestedEnvironment)
    assert.equal(colorsBefore.length, 1)
    assert.equal(surfacesAcrossColorsRestart.length, 1)
    process.kill(colorsBefore[0], "SIGKILL")

    const recoveredColors = await poll(
      "the supervisor to restart the Colors process",
      () => {
        const current = shellStatus(nestedEnvironment)
        if (!current) throw new Error("the supervisor stopped with Colors")
        const component = colorsComponent(current)
        return component?.state === "operational" &&
          component.restarts === 1 &&
          current.colors?.state === "published" &&
          current.colors?.palette?.paletteId === "builtin:coastline" &&
          current.colors?.palette?.serviceGeneration === 1 &&
          current.bars?.count === 1
          ? current
          : null
      },
    )
    assert.equal(colorsComponent(recoveredColors).lastExitStatus !== null, true)
    assert.notEqual(colorsComponent(recoveredColors).lastFailureCode, null)
    const colorsAfter = colorsProcessIds(nestedEnvironment)
    assert.equal(colorsAfter.length, 1)
    assert.notEqual(colorsAfter[0], colorsBefore[0])
    assert.deepEqual(
      surfacesProcessIds(nestedEnvironment),
      surfacesAcrossColorsRestart,
      "restarting Colors recreated the presentation process",
    )

    // The reason the surfaces run in their own process: a fault there must
    // cost the panels and nothing else. Kill the child outright and require
    // that the supervisor keeps answering throughout and brings it back.
    const surfacesBefore = surfacesProcessIds(nestedEnvironment)
    assert.equal(
      surfacesBefore.length,
      1,
      `expected one surfaces process, saw ${surfacesBefore.length}`,
    )

    const beforeKill = shellStatus(nestedEnvironment)
    assert.equal(dashComponent(beforeKill)?.state, "operational")
    assert.equal(dashComponent(beforeKill)?.restarts, 0)

    process.kill(surfacesBefore[0], "SIGKILL")

    // The isolation claim is that the supervisor keeps answering, not that the
    // outage is observable — the first restart is deliberately immediate, so
    // the child is usually back before a status call can catch it missing.
    // Every request from here on must therefore succeed; a null answer means
    // the supervisor went down with its child, which is the failure this whole
    // split exists to prevent.
    const recovered = await poll(
      "the supervisor to restart the surfaces process",
      () => {
        const current = shellStatus(nestedEnvironment)
        if (!current) {
          throw new Error(
            "the supervisor stopped answering after the surfaces process was killed",
          )
        }
        assert.equal(current.running, true)
        const dash = dashComponent(current)
        return dash?.state === "operational" &&
          dash.restarts === 1 &&
          current.bars?.count === 1 &&
          current.bars?.outputs?.[0]?.connector === "WAYLAND-1"
          ? current
          : null
      },
    )
    assert.equal(dashComponent(recovered).restarts, 1)
    assert.equal(dashComponent(recovered).lastExitStatus !== null, true)
    assert.notEqual(dashComponent(recovered).lastFailureCode, null)
    assert.equal(colorsComponent(recovered)?.state, "operational")
    assert.deepEqual(colorsProcessIds(nestedEnvironment), colorsAfter)

    const surfacesAfter = surfacesProcessIds(nestedEnvironment)
    assert.equal(surfacesAfter.length, 1)
    assert.notEqual(
      surfacesAfter[0],
      surfacesBefore[0],
      "the surfaces process was not actually replaced",
    )

    await poll("the restarted surfaces to expose their layer again", () => {
      const namespaces = collectStrings(
        nestedJson(environment, instance, "layers"),
      )
      return namespaces.includes("hyprshelld:dash:dash1:WAYLAND-1") ? true : null
    })

    // A child that is alive but no longer services its channel is just as
    // unavailable as one that crashed. Freeze it, make a real status request
    // hit the bounded timeout, and require the supervisor to replace it while
    // continuing to answer commands itself.
    const responsiveSurfaces = surfacesProcessIds(nestedEnvironment)
    assert.equal(responsiveSurfaces.length, 1)
    process.kill(responsiveSurfaces[0], "SIGSTOP")

    // A control-plane-only command must not touch the presentation channel.
    // It still answers immediately while the child cannot read or write.
    const pingWhileSurfacesHung = run([shellExecutable, "ping"], {
      env: nestedEnvironment,
      timeoutMs: 1_000,
    })
    assert.equal(
      pingWhileSurfacesHung.status,
      0,
      pingWhileSurfacesHung.stderr || pingWhileSurfacesHung.stdout,
    )
    assert.equal(
      JSON.parse(pingWhileSurfacesHung.stdout)?.result?.reply,
      "pong",
    )

    const timedOutStatus = run([shellExecutable, "status"], {
      env: nestedEnvironment,
      timeoutMs: 5_000,
    })
    assert.equal(
      timedOutStatus.status,
      0,
      timedOutStatus.stderr || timedOutStatus.stdout,
    )
    const timedOutResponse = JSON.parse(timedOutStatus.stdout)
    assert.equal(timedOutResponse?.ok, true)
    assert.equal(timedOutResponse?.result?.running, true)
    assert.notEqual(
      dashComponent(timedOutResponse?.result)?.state,
      "operational",
      "a timed-out component was still reported operational",
    )
    const recoveredFromHang = await poll(
      "the supervisor to replace an unresponsive surfaces process",
      () => {
        const current = shellStatus(nestedEnvironment)
        if (!current) {
          throw new Error(
            "the supervisor stopped answering after the surfaces process wedged",
          )
        }
        const ids = surfacesProcessIds(nestedEnvironment)
        const dash = dashComponent(current)
        return dash?.state === "operational" &&
          dash.restarts === 2 &&
          current.bars?.count === 1 &&
          ids.length === 1 &&
          ids[0] !== responsiveSurfaces[0]
          ? current
          : null
      },
    )
    assert.equal(dashComponent(recoveredFromHang).restarts, 2)

    // Settings is a separate application, not a shell surface. It must open
    // without the shell's involvement, and a second invocation must reach the
    // running instance rather than starting another.
    const settingsName = "io.github.coastlinesec.hyprshelld.Settings"
    assert.equal(
      applicationNameOwned(nestedEnvironment, settingsName),
      false,
      "Settings was already running before it was opened",
    )

    const openSettings = run([shellExecutable, "settings"], {
      env: nestedEnvironment,
    })
    assert.equal(openSettings.status, 0, openSettings.stderr || openSettings.stdout)
    assert.equal(
      JSON.parse(openSettings.stdout)?.result?.opening,
      "settings",
    )

    await poll("Settings to take its application name", () =>
      applicationNameOwned(nestedEnvironment, settingsName) ? true : null,
    )
    const settingsPids = settingsProcessIds(nestedEnvironment)
    assert.equal(
      settingsPids.length,
      1,
      `expected one Settings process, saw ${settingsPids.length}`,
    )

    const reopenSettings = run([shellExecutable, "settings"], {
      env: nestedEnvironment,
    })
    assert.equal(
      reopenSettings.status,
      0,
      reopenSettings.stderr || reopenSettings.stdout,
    )
    await sleep(1_000)
    assert.deepEqual(
      settingsProcessIds(nestedEnvironment),
      settingsPids,
      "reopening Settings started a second process instead of focusing",
    )

    // Opening Settings must not disturb the shell it does not belong to.
    const withSettings = shellStatus(nestedEnvironment)
    assert.equal(withSettings?.bars?.count, 1)
    assert.equal(dashComponent(withSettings)?.state, "operational")

    for (const pid of settingsPids) {
      try {
        process.kill(pid, "SIGTERM")
      } catch {
        // Already gone; the ownership poll below is the real check.
      }
    }
    await poll("Settings to release its application name", () =>
      applicationNameOwned(nestedEnvironment, settingsName) ? null : true,
    )

    const quit = run([shellExecutable, "quit"], { env: nestedEnvironment })
    assert.equal(quit.status, 0, quit.stderr || quit.stdout)
    const quitPayload = JSON.parse(quit.stdout)
    assert.equal(quitPayload?.result?.quitting, true)

    await poll(
      "HyprShelld to release its application bus name",
      () => !applicationNameOwned(nestedEnvironment),
    )
    await poll("the owned HyprShelld process group to exit", () =>
      !processGroupAlive(shell.pid),
    )
    await poll("bar layer teardown", () => {
      const result = nestedCommand(environment, instance, ["-j", "layers"])
      if (result.status !== 0) {
        throw new Error(result.stderr || result.stdout || "hyprctl layers failed")
      }
      const values = collectStrings(JSON.parse(result.stdout))
      if (values.some((value) => value.startsWith("hyprshelld:dash:"))) {
        throw new Error(`namespace remained in ${result.stdout.slice(0, 1_000)}`)
      }
      return true
    })

    // A second panel definition joins the collection live: dash2 on the
    // bottom edge must coexist with dash1 on top — two surfaces, two
    // namespaces, independent identities — and removing it must retire only
    // its own surface.
    mkdirSync(shellConfigRoot, { recursive: true })
    const collectionConfig = (panels) => {
      writeFileSync(
        shellConfigPath,
        JSON.stringify({
          version: 2,
          animations: { enabled: false },
          fluidGlass: { enabled: false },
          dashPanels: { nextOrdinal: 3, panels },
        }),
        { mode: 0o600 },
      )
    }
    const dashOne = {
      id: "dash1",
      displayName: "Dash Panel",
      enabled: true,
      edge: "top",
      fluidGlassEnabled: true,
      monitorTarget: { mode: "all" },
    }
    const dashTwo = {
      id: "dash2",
      displayName: "Second Panel",
      enabled: true,
      edge: "bottom",
      fluidGlassEnabled: true,
      monitorTarget: { mode: "all" },
    }
    collectionConfig([dashOne, dashTwo])
    const collectionShell = spawn(shellExecutable, [], {
      cwd: projectRoot,
      detached: true,
      env: nestedEnvironment,
      stdio: ["ignore", shellStdoutFd, shellStderrFd],
    })
    clients.push(collectionShell)
    await poll("the collection shell bus name", () => {
      if (
        collectionShell.exitCode !== null ||
        collectionShell.signalCode !== null
      ) {
        throw new Error("collection shell exited before registering")
      }
      return applicationNameOwned(nestedEnvironment)
    })
    const twoPanels = await poll("two panels on one monitor", () => {
      const current = shellStatus(nestedEnvironment)
      if (!current) return null
      const namespaces = collectStrings(
        nestedJson(environment, instance, "layers"),
      )
      return current.bars.count === 2 &&
        current.bars.panels.length === 2 &&
        namespaces.includes("hyprshelld:dash:dash1:WAYLAND-1") &&
        namespaces.includes("hyprshelld:dash:dash2:WAYLAND-1")
        ? current
        : null
    })
    assert.deepEqual(
      twoPanels.bars.panels.map(({ id }) => id),
      ["dash1", "dash2"],
    )
    assert.deepEqual(
      twoPanels.bars.outputs.map(({ instanceId }) => instanceId).sort(),
      ["dash1@WAYLAND-1", "dash2@WAYLAND-1"],
    )
    assert.deepEqual(
      twoPanels.bars.outputs.map(({ edge }) => edge).sort(),
      ["bottom", "top"],
    )

    // Dropping dash2 from the file retires exactly its surface.
    collectionConfig([dashOne])
    const collectionReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      collectionReload.status,
      0,
      collectionReload.stderr || collectionReload.stdout,
    )
    await poll("the second panel to retire alone", () => {
      const current = shellStatus(nestedEnvironment)
      if (!current) return null
      const namespaces = collectStrings(
        nestedJson(environment, instance, "layers"),
      )
      return current.bars.count === 1 &&
        current.bars.outputs[0].instanceId === "dash1@WAYLAND-1" &&
        namespaces.includes("hyprshelld:dash:dash1:WAYLAND-1") &&
        !namespaces.includes("hyprshelld:dash:dash2:WAYLAND-1")
        ? current
        : null
    })
    const collectionQuit = run([shellExecutable, "quit"], {
      env: nestedEnvironment,
    })
    assert.equal(collectionQuit.status, 0)
    await poll(
      "the collection shell to release its bus name",
      () => !applicationNameOwned(nestedEnvironment),
    )
    await poll("the collection shell group to exit", () =>
      !processGroupAlive(collectionShell.pid),
    )

    // The give-up branch, live: a surfaces child that fails deterministically
    // is restarted through the whole burst — immediately, then 1, 2, 4 and
    // 8 seconds — and then left down for good, with the supervisor answering
    // status and ping the entire time. A copied launcher whose runtime
    // directory carries a broken hyprshelld-surfaces stands in for the fault.
    const stubRoot = join(root, "give-up")
    mkdirSync(stubRoot, { recursive: true })
    copyFileSync(shellExecutable, join(stubRoot, "hyprshelld"))
    copyFileSync(
      join(projectRoot, "build", "hyprshelld.js"),
      join(stubRoot, "hyprshelld.js"),
    )
    writeFileSync(
      join(stubRoot, "hyprshelld-surfaces"),
      "#!/usr/bin/bash\nexit 3\n",
      { mode: 0o755 },
    )
    chmodSync(join(stubRoot, "hyprshelld"), 0o755)
    stubShell = spawn(join(stubRoot, "hyprshelld"), [], {
      cwd: projectRoot,
      detached: true,
      env: nestedEnvironment,
      stdio: ["ignore", shellStdoutFd, shellStderrFd],
    })
    await poll("the stubbed HyprShelld application bus name", () => {
      if (stubShell.exitCode !== null || stubShell.signalCode !== null) {
        throw new Error(
          "stubbed HyprShelld exited before registering its application bus name",
        )
      }
      return applicationNameOwned(nestedEnvironment)
    })
    const gaveUp = await poll(
      "the supervisor to give up after the restart burst",
      () => {
        const current = shellStatus(nestedEnvironment)
        if (!current) {
          throw new Error(
            "the supervisor stopped answering during the restart burst",
          )
        }
        assert.equal(current.running, true)
        const state = dashComponent(current)?.state
        assert.ok(
          ["starting", "configuring", "operational", "restarting", "failed"]
            .includes(state),
          `unexpected Dash component state ${state}`,
        )
        return state === "failed" ? current : null
      },
      30_000,
    )
    assert.equal(dashComponent(gaveUp).restarts, 5)
    assert.equal(dashComponent(gaveUp).lastExitStatus, 3)
    assert.equal(gaveUp.bars.count, 0)

    // Given up means down for good: nothing may revive the child later.
    await sleep(1_500)
    const stillDown = shellStatus(nestedEnvironment)
    assert.equal(dashComponent(stillDown)?.state, "failed")
    assert.equal(dashComponent(stillDown)?.restarts, 5)
    const pingAfterGiveUp = run([shellExecutable, "ping"], {
      env: nestedEnvironment,
    })
    assert.equal(
      pingAfterGiveUp.status,
      0,
      pingAfterGiveUp.stderr || pingAfterGiveUp.stdout,
    )
    assert.equal(
      JSON.parse(pingAfterGiveUp.stdout)?.result?.reply,
      "pong",
    )

    // Manual recovery clears the burst latch. Replace the deterministic
    // fault with the real worker, ask the daemon to restart only Dash, and
    // require the existing control-plane process to become operational.
    copyFileSync(
      join(projectRoot, "build", "hyprshelld-surfaces"),
      join(stubRoot, "hyprshelld-surfaces"),
    )
    copyFileSync(
      join(projectRoot, "build", "hyprshelld-surfaces.js"),
      join(stubRoot, "hyprshelld-surfaces.js"),
    )
    chmodSync(join(stubRoot, "hyprshelld-surfaces"), 0o755)
    const manualRestart = run(
      [shellExecutable, "component", "restart", "dash"],
      { env: nestedEnvironment },
    )
    assert.equal(
      manualRestart.status,
      0,
      manualRestart.stderr || manualRestart.stdout,
    )
    assert.deepEqual(JSON.parse(manualRestart.stdout)?.result, {
      component: "dash",
      restarting: true,
    })
    const manuallyRecovered = await poll(
      "the manually restarted Dash component to become operational",
      () => {
        const current = shellStatus(nestedEnvironment)
        const dash = dashComponent(current)
        return dash?.state === "operational" &&
          dash.appliedConfigurationGeneration ===
            dash.desiredConfigurationGeneration &&
          current?.bars?.count === 1
          ? current
          : null
      },
    )
    assert.equal(dashComponent(manuallyRecovered).restarts, 5)

    const stubQuit = run([shellExecutable, "quit"], { env: nestedEnvironment })
    assert.equal(stubQuit.status, 0, stubQuit.stderr || stubQuit.stdout)
    await poll(
      "the stubbed HyprShelld to release its application bus name",
      () => !applicationNameOwned(nestedEnvironment),
    )
    await poll("the stubbed HyprShelld process group to exit", () =>
      !processGroupAlive(stubShell.pid),
    )

    verifiedNamespace = layers.namespace
  } catch (error) {
    printLogs(root)
    throw error
  } finally {
    for (const client of clients) {
      await stopProcessGroup(client)
    }
    await stopProcessGroup(stubShell)
    shellStopped = await stopProcessGroup(shell)
    compositorStopped = await stopProcessGroup(compositor)
    closeSync(stdoutFd)
    closeSync(stderrFd)
    closeSync(shellStdoutFd)
    closeSync(shellStderrFd)
    rmSync(root, { recursive: true, force: true })
  }

  assert.equal(shellStopped, true, "owned HyprShelld process group did not exit")
  assert.equal(compositorStopped, true, "nested Hyprland process group did not exit")
  assert.equal(existsSync(root), false, "temporary runtime tree was not removed")
  process.stdout.write(
    `PASS: nested Hyprland started HyprShelld, exposed ${verifiedNamespace}, and shut it down cleanly\n`,
  )
}

function runInPrivateBus() {
  if (!toolPath("dbus-run-session")) {
    process.stdout.write("SKIP: dbus-run-session is not available\n")
    process.exit(77)
  }
  const result = spawnSync(
    "dbus-run-session",
    ["--", process.execPath, fileURLToPath(import.meta.url)],
    {
      cwd: projectRoot,
      encoding: "utf8",
      env: { ...process.env, HYPRSHELLD_NESTED_DBUS: "1" },
      timeout: 90_000,
    },
  )
  if (result.stdout) process.stdout.write(result.stdout)
  if (result.stderr) process.stderr.write(result.stderr)
  if (result.error) {
    process.stderr.write(`FAIL: ${result.error.message}\n`)
    process.exit(1)
  }
  process.exit(result.status ?? 1)
}

if (process.env.HYPRSHELLD_NESTED_DBUS !== "1") {
  runInPrivateBus()
} else {
  try {
    await executeHarness()
  } catch (error) {
    if (error instanceof RuntimeSkip) {
      process.stdout.write(`SKIP: ${error.message}\n`)
      process.exit(77)
    }
    process.stderr.write(
      `FAIL: ${error instanceof Error ? error.stack ?? error.message : String(error)}\n`,
    )
    process.exit(1)
  }
}
