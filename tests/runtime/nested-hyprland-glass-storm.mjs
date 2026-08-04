import assert from "node:assert/strict"
import { spawn, spawnSync } from "node:child_process"
import { createHash } from "node:crypto"
import {
  accessSync,
  chmodSync,
  closeSync,
  constants,
  existsSync,
  mkdirSync,
  mkdtempSync,
  openSync,
  readFileSync,
  readdirSync,
  rmSync,
  statSync,
  writeFileSync,
} from "node:fs"
import { delimiter, dirname, isAbsolute, join } from "node:path"
import { tmpdir } from "node:os"
import { fileURLToPath } from "node:url"
import { assertBundleIsFresh } from "./bundleFreshness.mjs"

const projectRoot = dirname(dirname(dirname(fileURLToPath(import.meta.url))))
assertBundleIsFresh(projectRoot)
const pluginRoot =
  process.env.HYPRSHELLD_HYPRFLUIDGLASS_ROOT ??
  join(dirname(projectRoot), "HyprFluidGlass")
const shellExecutable = join(projectRoot, "build", "hyprshelld")
const REQUIRED_TOOLS = [
  "Hyprland",
  "hyprctl",
  "dbus-run-session",
  "gdbus",
  "gjs",
  "cmake",
  "c++",
  "ctest",
  "git",
  "pkg-config",
]
const POLL_INTERVAL_MS = 100
const START_TIMEOUT_MS = 20_000
const GLASS_TIMEOUT_MS = 30_000
const COMMAND_TIMEOUT_MS = 5_000
const PRESERVE_ARTIFACTS = process.env.HYPRSHELLD_PRESERVE_GLASS_ARTIFACTS === "1"
const ALLOW_DIRTY_PLUGIN =
  process.env.HYPRSHELLD_ALLOW_DIRTY_HYPRFLUIDGLASS === "1"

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
    cwd: options.cwd ?? projectRoot,
    encoding: "utf8",
    timeout: options.timeoutMs ?? COMMAND_TIMEOUT_MS,
    env: options.env ?? process.env,
    maxBuffer: 16 * 1024 * 1024,
  })
  return {
    status: result.status,
    signal: result.signal,
    error: result.error,
    stdout: result.stdout ?? "",
    stderr: result.stderr ?? "",
  }
}

function checked(argv, options = {}) {
  const result = run(argv, options)
  if (result.status !== 0) {
    throw new Error(
      `${argv[0]} failed with status ${String(result.status)}: ` +
      `${(result.stderr || result.stdout).slice(0, 4_000)}`,
    )
  }
  return result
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

function scopedHyprctl(environment, nestedInstance, args, timeoutMs) {
  const primaryInstance = process.env.HYPRLAND_INSTANCE_SIGNATURE ?? ""
  assert.ok(nestedInstance, "nested Hyprland instance is empty")
  assert.notEqual(
    nestedInstance,
    primaryInstance,
    "refusing to mutate the primary Hyprland instance",
  )
  return run(
    ["hyprctl", "--instance", nestedInstance, ...args],
    { env: environment, timeoutMs },
  )
}

function checkedHyprctl(environment, nestedInstance, args, timeoutMs) {
  const result = scopedHyprctl(
    environment,
    nestedInstance,
    args,
    timeoutMs,
  )
  if (result.status !== 0) {
    throw new Error(
      `nested hyprctl ${args[0]} failed: ` +
      `${(result.stderr || result.stdout).slice(0, 4_000)}`,
    )
  }
  return result
}

function hfgRequest(environment, nestedInstance, operation) {
  const result = checkedHyprctl(
    environment,
    nestedInstance,
    ["-j", "hyprfluidglass", JSON.stringify({
      version: 2,
      operation,
      request_id: `nested-${operation}`,
    })],
  )
  const payload = JSON.parse(result.stdout)
  assert.equal(payload.ok, true, JSON.stringify(payload.error ?? payload))
  return payload.result
}

function pluginList(environment, nestedInstance) {
  const result = checkedHyprctl(
    environment,
    nestedInstance,
    ["-j", "plugin", "list"],
  )
  const parsed = JSON.parse(result.stdout)
  return Array.isArray(parsed) ? parsed : []
}

function verifyPluginLoaded(
  environment,
  nestedInstance,
  pluginVersion,
) {
  const plugins = pluginList(environment, nestedInstance)
  const loaded = plugins.find(({ name }) => name === "hyprfluidglass")
  assert.ok(loaded, "HyprFluidGlass is absent from the nested plugin list")
  assert.equal(loaded.version, pluginVersion)
  return loaded
}

function unloadVerifiedPlugin(
  environment,
  nestedInstance,
  artifact,
) {
  checkedHyprctl(
    environment,
    nestedInstance,
    ["plugin", "unload", artifact],
    10_000,
  )
  assert.equal(
    pluginList(environment, nestedInstance)
      .some(({ name }) => name === "hyprfluidglass"),
    false,
    "HyprFluidGlass remained loaded after nested unload",
  )
}

function applicationNameOwned(environment) {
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
      "io.github.coastlinesec.hyprshelld",
    ],
    { env: environment },
  )
  if (result.status !== 0) {
    throw new Error(result.stderr || result.stdout || "D-Bus ownership query failed")
  }
  return result.stdout.includes("true")
}

function shellStatus(environment) {
  const result = run([shellExecutable, "status"], { env: environment })
  if (result.status !== 0) return null
  const parsed = JSON.parse(result.stdout)
  return parsed?.ok ? parsed.result : null
}

function assertFloatingBar(output) {
  assert.equal(output.attachment, "floating")
  assert.equal(output.attachmentReason, "active-workspace-not-maximized")
  assert.deepEqual(output.geometry.margins, {
    top: 8,
    right: 12,
    bottom: 8,
    left: 12,
  })
  assert.equal(output.edge, "top")
  assert.equal(output.orientation, "horizontal")
  assert.equal(output.geometry.edge, "top")
  assert.deepEqual(output.geometry.anchors, ["top", "left", "right"])
  assert.equal(output.geometry.thickness, 44)
  assert.equal(output.geometry.reservedExtent, 60)
  assert.equal(output.geometry.envelopeExtent, 60)
  assert.deepEqual(output.geometry.cornerRadii, {
    topLeft: 18,
    topRight: 18,
    bottomRight: 18,
    bottomLeft: 18,
  })
  assert.equal(output.geometry.fluidGlassShape, "rounded-rect")
}

function assertAttachedBar(output) {
  assert.equal(output.attachment, "attached")
  assert.equal(output.attachmentReason, "active-workspace-maximized")
  assert.deepEqual(output.geometry.margins, {
    top: 0,
    right: 0,
    bottom: 0,
    left: 0,
  })
  assert.equal(output.edge, "top")
  assert.equal(output.orientation, "horizontal")
  assert.equal(output.geometry.edge, "top")
  assert.deepEqual(output.geometry.anchors, ["top", "left", "right"])
  assert.equal(output.geometry.thickness, 44)
  assert.equal(output.geometry.reservedExtent, 44)
  assert.equal(output.geometry.envelopeExtent, 44)
  assert.deepEqual(output.geometry.cornerRadii, {
    topLeft: 0,
    topRight: 0,
    bottomRight: 0,
    bottomLeft: 0,
  })
  assert.equal(output.geometry.fluidGlassShape, "rounded-rect")
}

function processGroupAlive(processGroupId) {
  if (!processGroupId) return false
  try {
    process.kill(-processGroupId, 0)
    return true
  } catch {
    return false
  }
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
  const matching = collectLayerRecords(JSON.parse(
    checkedHyprctl(
      environment,
      instance,
      ["-j", "layers"],
    ).stdout,
  )).filter((layer) => layer.namespace === namespace)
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

function dashLayersByOutput(value) {
  if (!value || typeof value !== "object" || Array.isArray(value)) return {}
  return Object.fromEntries(
    Object.entries(value)
      .map(([output, layers]) => [
        output,
        [...new Set(
          collectStrings(layers)
            .filter((item) => item.startsWith("hyprshelld:dash:")),
        )].sort(),
      ])
      .filter(([, namespaces]) => namespaces.length > 0)
      .sort(([left], [right]) => left.localeCompare(right)),
  )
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

function buildPlugin(buildRoot) {
  if (!existsSync(join(pluginRoot, "CMakeLists.txt"))) {
    throw new RuntimeSkip(`HyprFluidGlass checkout not found at ${pluginRoot}`)
  }
  const pluginCommit = checked(
    ["git", "rev-parse", "HEAD"],
    { cwd: pluginRoot },
  ).stdout.trim()
  const pluginStatus = checked(
    ["git", "status", "--short"],
    { cwd: pluginRoot },
  ).stdout.trim()
  if (!ALLOW_DIRTY_PLUGIN) {
    assert.equal(pluginStatus, "", "HyprFluidGlass checkout must be clean")
  }

  checked(
    [
      "cmake",
      "-S",
      pluginRoot,
      "-B",
      buildRoot,
      "-DCMAKE_BUILD_TYPE=RelWithDebInfo",
      "-DBUILD_TESTING=ON",
    ],
    { cwd: pluginRoot, timeoutMs: 180_000 },
  )
  checked(
    ["cmake", "--build", buildRoot, "--parallel", "2"],
    { cwd: pluginRoot, timeoutMs: 900_000 },
  )
  const testResult = checked(
    ["ctest", "--test-dir", buildRoot, "--output-on-failure"],
    { cwd: pluginRoot, timeoutMs: 600_000 },
  )
  const artifact = join(buildRoot, "hyprfluidglass.so")
  assert.equal(existsSync(artifact), true, "plugin artifact was not produced")
  const pluginVersion = readFileSync(join(pluginRoot, "CMakeLists.txt"), "utf8")
    .match(/project\(hyprfluidglass VERSION ([^ ]+)/)?.[1]
  const hyprlandVersion = checked(
    ["pkg-config", "--modversion", "hyprland"],
    { cwd: pluginRoot },
  ).stdout.trim()
  const compiler = checked(
    ["c++", "--version"],
    { cwd: pluginRoot },
  ).stdout.split("\n")[0]
  const pluginTests = Number(
    testResult.stdout.match(/out of ([0-9]+)/)?.[1] ?? "0",
  )
  assert.ok(pluginTests > 0, "plugin test count was not reported")
  return {
    artifact,
    artifactHash: createHash("sha256")
      .update(readFileSync(artifact))
      .digest("hex"),
    buildType: "RelWithDebInfo",
    compiler,
    hyprlandVersion,
    pluginCommit,
    pluginTests,
    pluginVersion,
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
  const primaryInstance = process.env.HYPRLAND_INSTANCE_SIGNATURE
  if (!parentRuntime || !parentDisplay || !primaryInstance) {
    throw new RuntimeSkip("a primary Hyprland Wayland session is required")
  }
  const parentSocket = isAbsolute(parentDisplay)
    ? parentDisplay
    : join(parentRuntime, parentDisplay)
  if (!existsSync(parentSocket)) {
    throw new RuntimeSkip(`parent Wayland socket does not exist: ${parentSocket}`)
  }
  const primaryPluginsBefore = checked(
    ["hyprctl", "-j", "--instance", primaryInstance, "plugin", "list"],
  ).stdout

  const root = mkdtempSync(join(tmpdir(), "hyprshelld-glass-"))
  const runtimeRoot = mkdtempSync(join(parentRuntime, "h-"))
  const configHome = join(root, "config")
  const stateHome = join(root, "state")
  const cacheHome = join(root, "cache")
  const home = join(root, "home")
  const buildRoot = join(root, "plugin-build")
  const nestedMonitorMode = Object.freeze({
    width: 1280,
    height: 720,
  })
  let build = null
  let writeMonitorTarget = null
  let fds = {}
  const hyprlandConfig = join(root, "hyprland.conf")
  const clientPath = join(root, "runtime-client.mjs")
  const logPaths = {
    hyprlandOut: join(root, "hyprland.stdout.log"),
    hyprlandErr: join(root, "hyprland.stderr.log"),
    shellOut: join(root, "hyprshelld.stdout.log"),
    shellErr: join(root, "hyprshelld.stderr.log"),
  }
  try {
    for (const path of [configHome, stateHome, cacheHome, home, buildRoot]) {
      mkdirSync(path, { recursive: true })
    }
    chmodSync(runtimeRoot, 0o700)

    build = buildPlugin(buildRoot)
    const installedHyprlandVersion = checked(["Hyprland", "--version"]).stdout
      .match(/Hyprland ([0-9.]+)/)?.[1]
    assert.ok(
      installedHyprlandVersion,
      "installed Hyprland version could not be determined",
    )
    assert.equal(
      build.hyprlandVersion,
      installedHyprlandVersion,
      "HyprFluidGlass headers do not match the installed Hyprland version",
    )

    writeFileSync(
      hyprlandConfig,
      [
        `monitor = ,${nestedMonitorMode.width}x${nestedMonitorMode.height}@60,auto,1`,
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
        "    enabled = true",
        "    bezier = storm, 0.05, 0.9, 0.1, 1.05",
        "    animation = global, 1, 3, storm",
        "    animation = layers, 1, 4, storm, slide",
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
        'import GLib from "gi://GLib"',
        "const applicationId = GLib.getenv(\"HYPRSHELLD_RUNTIME_CLIENT_ID\") ??",
        "  \"io.github.coastlinesec.hyprshelld.runtime.glass\"",
        "const windowTitle = GLib.getenv(\"HYPRSHELLD_RUNTIME_CLIENT_TITLE\") ??",
        "  \"HyprShelld glass runtime\"",
        "const application = new Gtk.Application({",
        "  application_id: applicationId,",
        "})",
        "application.connect(\"activate\", () => {",
        "  const window = new Gtk.ApplicationWindow({",
        "    application,",
        "    title: windowTitle,",
        "    default_width: 480,",
        "    default_height: 320,",
        "  })",
        "  window.set_child(new Gtk.Label({ label: windowTitle }))",
        "  window.present()",
        "})",
        "application.run([])",
        "",
      ].join("\n"),
      { mode: 0o600 },
    )
    const shellConfigRoot = join(configHome, "hyprshelld")
    const shellConfigPath = join(shellConfigRoot, "config.json")
    mkdirSync(shellConfigRoot, { recursive: true })
    writeFileSync(
      shellConfigPath,
      JSON.stringify({
        version: 1,
        diagnostics: { level: "debug" },
        // Material is omitted so the harness exercises the shipped defaults,
        // which is what a live session actually runs.
        fluidGlass: { enabled: true },
      }),
      { mode: 0o600 },
    )
    writeMonitorTarget = (
      monitorTarget,
      floatingGeometry,
      fluidGlassEnabled = true,
      edge = "top",
    ) => {
      writeFileSync(
        shellConfigPath,
        JSON.stringify({
          version: 2,
          animations: { enabled: false },
          diagnostics: { level: "debug" },
          fluidGlass: { enabled: true },
          dashPanels: {
            nextOrdinal: 2,
            panels: [{
              id: "dash1",
              displayName: "Dash Panel",
              enabled: true,
              edge,
              fluidGlassEnabled,
              monitorTarget,
              ...(floatingGeometry ? { floatingGeometry } : {}),
            }],
          },
        }),
        { mode: 0o600 },
      )
    }

    fds = Object.fromEntries(
      Object.entries(logPaths).map(([key, path]) => [
        key,
        openSync(path, "w", 0o600),
      ]),
    )
  } catch (error) {
    printLogs(root)
    for (const fd of Object.values(fds)) closeSync(fd)
    if (!PRESERVE_ARTIFACTS) {
      rmSync(root, { recursive: true, force: true })
      rmSync(runtimeRoot, { recursive: true, force: true })
    }
    throw error
  }

  const environment = {
    ...process.env,
    AQ_BACKEND: "wayland",
    HOME: home,
    WAYLAND_DISPLAY: parentSocket,
    XDG_CACHE_HOME: cacheHome,
    XDG_CONFIG_HOME: configHome,
    XDG_RUNTIME_DIR: runtimeRoot,
    XDG_STATE_HOME: stateHome,
  }
  delete environment.HYPRLAND_INSTANCE_SIGNATURE

  let compositor = null
  let shell = null
  let clientWindow = null
  let secondaryClientWindow = null
  let nestedInstance = null
  let nestedEnvironment = null
  let pluginLoaded = false
  let shellStopped = false
  let compositorStopped = false
  let firstOwner = null
  let secondOwner = null
  const observed = []

  try {
    compositor = spawn("Hyprland", ["--config", hyprlandConfig], {
      cwd: root,
      detached: true,
      env: environment,
      stdio: ["ignore", fds.hyprlandOut, fds.hyprlandErr],
    })
    nestedInstance = await poll("nested Hyprland control sockets", () => {
      if (compositor.exitCode !== null || compositor.signalCode !== null) {
        throw new RuntimeSkip("nested Hyprland exited before creating control sockets")
      }
      return discoverInstance(runtimeRoot)
    })
    assert.notEqual(nestedInstance, primaryInstance)
    const nestedDisplay = await poll("nested Wayland display socket", () =>
      discoverWaylandDisplay(runtimeRoot),
    )
    nestedEnvironment = {
      ...environment,
      HYPRLAND_INSTANCE_SIGNATURE: nestedInstance,
      WAYLAND_DISPLAY: nestedDisplay,
    }

    assert.equal(pluginList(nestedEnvironment, nestedInstance).length, 0)
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["plugin", "load", build.artifact],
      10_000,
    )
    pluginLoaded = true
    verifyPluginLoaded(
      nestedEnvironment,
      nestedInstance,
      build.pluginVersion,
    )
    const capabilities = await poll(
      "HyprFluidGlass renderer readiness",
      () => {
        const current = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "capabilities",
        )
        return current.rendering_ready ? current : null
      },
    )
    assert.equal(capabilities.protocol_versions.includes(2), true)
    assert.equal(capabilities.target_kinds.includes("layer"), true)
    assert.equal(capabilities.shapes.includes("rounded-rect"), true)
    assert.equal(capabilities.shapes.includes("compound"), true)
    // The per-output liveness rows are the only presentation contract the
    // shell consumes now; the handoff/morph/visibility capability blocks are
    // deliberately unpinned so their deletion from the plugin cannot break
    // this gate.
    assert.equal(capabilities.output_liveness?.rows, true)
    assert.equal(capabilities.output_liveness?.continuous, true)

    shell = spawn(shellExecutable, [], {
      cwd: projectRoot,
      detached: true,
      env: nestedEnvironment,
      stdio: ["ignore", fds.shellOut, fds.shellErr],
    })
    await poll("the HyprShelld application bus name", () => {
      if (shell.exitCode !== null || shell.signalCode !== null) {
        throw new Error("HyprShelld exited before registering its application bus name")
      }
      return applicationNameOwned(nestedEnvironment)
    })

    const final = await poll("one drawn HyprShelld bar target", () => {
      const status = shellStatus(nestedEnvironment)
      if (!status) return null
      observed.push({
        desired: status.fluidGlass.desiredTargets,
        drawing: status.fluidGlass.drawingOutputs,
        glass: status.bars?.glass,
      })
      return status.fluidGlass.drawingOutputs?.length === 1 &&
        status.bars?.glass === 1
        ? status
        : null
    }, GLASS_TIMEOUT_MS)
    assert.equal(final.fluidGlass.configured, true)
    assert.equal(final.fluidGlass.transportActive, true)
    assert.equal(final.fluidGlass.pluginAvailable, true)
    assert.equal(final.fluidGlass.protocolCompatible, true)
    assert.equal(final.fluidGlass.rendererReady, true)
    assert.equal(final.fluidGlass.eventConnection, "connected")
    assert.equal(final.fluidGlass.desiredTargets, 1)
    assert.deepEqual(final.fluidGlass.drawingOutputs, ["WAYLAND-1"])
    assert.equal(final.fluidGlass.lastSynchronization, "liveness-confirmed")
    assert.equal(final.fluidGlass.lastErrorCode, null)
    assert.equal(final.fluidGlass.compositorInstance, nestedInstance)
    assert.equal(final.bars.count, 1)
    assert.equal(final.bars.neutral, 0)
    assert.equal(final.configuration.validity, "migrated")
    assert.deepEqual(final.bars.panels, [{
      id: "dash1",
      displayName: "Dash Panel",
      enabled: true,
      edge: "top",
      orientation: "horizontal",
      fluidGlassEnabled: true,
      globalFluidGlassEnabled: true,
      fluidGlassEligible: true,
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
    assert.equal(final.bars.clock.available, true)
    assert.match(final.bars.clock.text, / · /)
    assert.equal(final.bars.outputs[0].panelId, "dash1")
    assert.equal(final.bars.outputs[0].instanceId, "dash1@WAYLAND-1")
    assert.equal(
      final.bars.outputs[0].namespace,
      "hyprshelld:dash:dash1:WAYLAND-1",
    )
    assert.equal(final.bars.outputs[0].targetId, "dash-dash1-WAYLAND-1")
    assert.equal(final.bars.outputs[0].presentation, "glass")
    assert.equal(final.bars.outputs[0].fluidGlass.mode, "glass")
    assert.equal(final.bars.outputs[0].fluidGlass.reason, "drawn")
    assert.equal(final.bars.outputs[0].fluidGlass.targetPublished, true)
    assert.equal(
      final.bars.outputs[0].fluidGlass.targetId,
      "dash-dash1-WAYLAND-1",
    )
    assert.equal(final.bars.outputs[0].workspace.available, true)
    assertFloatingBar(final.bars.outputs[0])
    assert.equal(
      observed.some(({ desired, drawing, glass }) =>
        desired === 1 && drawing?.length === 0 && glass === 0),
      true,
      "neutral presentation was not observed before drawn acknowledgement",
    )

    const layers = checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["-j", "layers"],
    )
    assert.equal(
      collectStrings(JSON.parse(layers.stdout))
        .includes("hyprshelld:dash:dash1:WAYLAND-1"),
      true,
    )

    const firstPluginStatus = hfgRequest(
      nestedEnvironment,
      nestedInstance,
      "status",
    )
    assert.equal(firstPluginStatus.totals.sessions, 1)
    assert.equal(firstPluginStatus.totals.dynamic_targets, 1)
    assert.equal(firstPluginStatus.readiness.drawn, 1)
    firstOwner = firstPluginStatus.sessions[0].owner

    clientWindow = spawn("gjs", ["-m", clientPath], {
      cwd: root,
      detached: true,
      env: nestedEnvironment,
      stdio: "ignore",
    })
    await poll("the nested glass test client", () => {
      if (
        clientWindow.exitCode !== null ||
        clientWindow.signalCode !== null
      ) {
        throw new Error("nested glass test client exited")
      }
      const active = checkedHyprctl(
        nestedEnvironment,
        nestedInstance,
        ["-j", "activewindow"],
      )
      return JSON.parse(active.stdout)?.title === "HyprShelld glass runtime"
        ? true
        : null
    })

    // ── The visibility storm, under glass ────────────────────────────────
    // Rapid randomized tiled/maximize/fullscreen switching with the plugin
    // live: hide retires the target after grace, reveal republishes, and
    // liveness gates the material. Whatever state the window really lands
    // in, the bar must track it — and end the storm as glass, not neutral.
    const STORM_NAMESPACE = "hyprshelld:dash:dash1:WAYLAND-1"
    const seed = Number(process.env.HYPRSHELLD_STORM_SEED ?? Date.now() % 1_000_000)
    let rngState = seed >>> 0
    const rand = () => {
      rngState = (rngState * 1664525 + 1013904223) >>> 0
      return rngState / 2 ** 32
    }
    process.stdout.write(`storm seed ${seed}\n`)

    const layerBoxes = () => {
      const layers = JSON.parse(
        checkedHyprctl(nestedEnvironment, nestedInstance, ["-j", "layers"])
          .stdout,
      )
      const found = []
      const walk = (value) => {
        if (Array.isArray(value)) {
          for (const entry of value) walk(entry)
          return
        }
        if (value && typeof value === "object") {
          if (value.namespace === STORM_NAMESPACE) found.push(value)
          for (const entry of Object.values(value)) walk(entry)
        }
      }
      walk(layers)
      return found
    }

    const clientFullscreen = () => {
      const clients = JSON.parse(
        checkedHyprctl(nestedEnvironment, nestedInstance, ["-j", "clients"])
          .stdout,
      )
      const client = clients.find?.(
        ({ title }) => title === "HyprShelld glass runtime",
      )
      return client?.fullscreen ?? null
    }

    const dispatchState = (mode) => {
      checkedHyprctl(
        nestedEnvironment,
        nestedInstance,
        ["dispatch", "fullscreenstate", mode, mode],
      )
    }

    const describeObserved = () => {
      const current = shellStatus(nestedEnvironment)
      const output = current?.bars?.outputs?.[0]
      let pluginStatus = null
      try {
        pluginStatus = hfgRequest(nestedEnvironment, nestedInstance, "status")
      } catch {
        pluginStatus = null
      }
      return JSON.stringify({
        seed,
        clientFullscreen: clientFullscreen(),
        count: current?.bars?.count ?? null,
        state: output?.visibility?.state ?? null,
        mapped: output?.visibility?.mapped ?? null,
        input: output?.visibility?.input ?? null,
        retention: output?.visibility?.retention ?? null,
        attachment: output?.attachment ?? null,
        workspaceState: output?.workspaceState ?? null,
        presentation: output?.presentation ?? null,
        exclusiveZone: output?.transition?.exclusiveZone ?? null,
        recreation: output?.recreation ?? null,
        desiredTargets: current?.fluidGlass?.desiredTargets ?? null,
        drawingOutputs: current?.fluidGlass?.drawingOutputs ?? null,
        phase: current?.fluidGlass?.phase ?? null,
        lastSynchronization: current?.fluidGlass?.lastSynchronization ?? null,
        lastErrorCode: current?.fluidGlass?.lastErrorCode ?? null,
        dynamicTargets: pluginStatus?.totals?.dynamic_targets ?? null,
        pluginOutputs: pluginStatus?.outputs ?? null,
        layerBoxes: layerBoxes(),
      })
    }

    const converge = async (label) => {
      return poll(
        `storm convergence: ${label} (seed ${seed})`,
        () => {
          const reality = clientFullscreen()
          if (reality === null) throw new Error(describeObserved())
          const current = shellStatus(nestedEnvironment)
          const output = current?.bars?.outputs?.[0]
          if (!output) throw new Error(describeObserved())
          const boxes = layerBoxes()
          if (reality === 2) {
            const settled =
              output.visibility.state === "hidden" &&
              output.visibility.mapped === false &&
              output.visibility.input === "absent" &&
              output.transition.exclusiveZone === 0 &&
              output.presentation === "hidden" &&
              current.fluidGlass.desiredTargets === 0 &&
              boxes.length === 0
            if (settled) return current
            throw new Error(describeObserved())
          }
          const attachment = reality === 1 ? "attached" : "floating"
          const envelope = output.transition?.envelopeExtent ?? 0
          const settled =
            current.bars.count === 1 &&
            output.visibility.state === "visible" &&
            output.visibility.mapped === true &&
            output.visibility.input === "active" &&
            output.attachment === attachment &&
            output.recreation === "settled" &&
            // Under glass the panel must come back AS GLASS: the republished
            // target draws again and the liveness row reopens the gate.
            output.presentation === "glass" &&
            current.fluidGlass.desiredTargets === 1 &&
            current.fluidGlass.drawingOutputs.length === 1 &&
            boxes.length === 1 &&
            Math.abs(boxes[0].y) <= 1 &&
            Math.abs(boxes[0].h - envelope) <= 1
          if (settled) return current
          throw new Error(describeObserved())
        },
        20_000,
      )
    }

    // Calm reference passes before storming.
    dispatchState("0")
    await converge("calm floating")
    dispatchState("1")
    await converge("calm attached")
    dispatchState("2")
    await converge("calm hidden")
    dispatchState("0")
    await converge("calm floating again")

    const MODES = ["0", "1", "2"]
    for (let round = 0; round < 8; round += 1) {
      const flips = 12 + Math.floor(rand() * 8)
      for (let flip = 0; flip < flips; flip += 1) {
        dispatchState(MODES[Math.floor(rand() * MODES.length)])
        await sleep(15 + Math.floor(rand() * 180))
        const boxes = layerBoxes()
        if (boxes.length > 1) {
          throw new Error(
            `duplicate layer surfaces mid-storm: ${describeObserved()}`,
          )
        }
        const current = shellStatus(nestedEnvironment)
        if (current && current.bars.count !== 1) {
          throw new Error(
            `panel count ${current.bars.count} mid-storm: ${describeObserved()}`,
          )
        }
      }
      dispatchState(MODES[round % MODES.length])
      await converge(`storm round ${round}`)
    }

    // The by-hand breaker: fullscreen, tiled, straight to maximize.
    for (const gap of [15, 30, 60, 120, 250, 400]) {
      dispatchState("2")
      await sleep(gap)
      dispatchState("0")
      await sleep(gap)
      dispatchState("1")
      await converge(`fullscreen->tiled->maximize at ${gap}ms`)
      dispatchState("0")
      await converge(`release to floating after ${gap}ms sequence`)
    }

    const quit = run([shellExecutable, "quit"], { env: nestedEnvironment })
    assert.equal(quit.status, 0, quit.stderr || quit.stdout)
    await poll(
      "HyprShelld to release its application bus name",
      () => !applicationNameOwned(nestedEnvironment),
    )
    await poll("the HyprShelld process group to exit", () =>
      !processGroupAlive(shell.pid),
    )
    await poll("the v2 session and all renderer resources to close", () => {
      const status = hfgRequest(nestedEnvironment, nestedInstance, "status")
      return status.totals.sessions === 0 &&
        status.totals.dynamic_targets === 0 &&
        status.renderer.presentations === 0 &&
        status.renderer.capture_resources === 0 &&
        status.renderer.draws === 0 &&
        status.renderer.direct_scanout_leases === 0 &&
        // Strict on purpose: the retired protocol's aggregates must stay
        // gone. A returning key would mean two protocols coexist again.
        !("presentation_handoffs" in status) &&
        !("presentation_morphs" in status) &&
        !("visibility_transitions" in status)
        ? status
        : null
    })
    await poll("bar layer teardown", () => {
      const result = checkedHyprctl(
        nestedEnvironment,
        nestedInstance,
        ["-j", "layers"],
      )
      return !collectStrings(JSON.parse(result.stdout))
        .some((value) => value.startsWith("hyprshelld:dash:"))
    })

    unloadVerifiedPlugin(
      nestedEnvironment,
      nestedInstance,
      build.artifact,
    )
    pluginLoaded = false
  } catch (error) {
    printLogs(root)
    throw error
  } finally {
    if (pluginLoaded && nestedEnvironment && nestedInstance && build) {
      try {
        unloadVerifiedPlugin(
          nestedEnvironment,
          nestedInstance,
          build.artifact,
        )
      } catch {}
    }
    await stopProcessGroup(clientWindow)
    await stopProcessGroup(secondaryClientWindow)
    shellStopped = await stopProcessGroup(shell)
    compositorStopped = await stopProcessGroup(compositor)
    for (const fd of Object.values(fds)) closeSync(fd)
    if (!PRESERVE_ARTIFACTS) {
      rmSync(root, { recursive: true, force: true })
      rmSync(runtimeRoot, { recursive: true, force: true })
    }
  }

  assert.equal(shellStopped, true, "owned HyprShelld process group did not exit")
  assert.equal(compositorStopped, true, "nested Hyprland process group did not exit")
  assert.ok(build, "plugin build metadata is unavailable")
  if (!PRESERVE_ARTIFACTS) {
    assert.equal(existsSync(root), false, "temporary runtime tree was not removed")
    assert.equal(
      existsSync(runtimeRoot),
      false,
      "temporary socket tree was not removed",
    )
  }
  const primaryPluginsAfter = checked(
    ["hyprctl", "-j", "--instance", primaryInstance, "plugin", "list"],
  ).stdout
  assert.deepEqual(
    JSON.parse(primaryPluginsAfter),
    JSON.parse(primaryPluginsBefore),
    "primary compositor plugin state changed",
  )

  process.stdout.write(
    `PASS: glass storm survived on HyprFluidGlass ${build.pluginVersion} ${build.pluginCommit.slice(0, 12)} ` +
    `drew hyprshelld:dash:dash1:WAYLAND-1, failed neutral, and recovered in nested Hyprland; ` +
    `Hyprland ${build.hyprlandVersion}; ${build.compiler}; ${build.buildType}; ` +
    `${build.pluginTests} plugin tests; artifact ${build.artifact}; ` +
    `SHA256 ${build.artifactHash}\n`,
  )
  if (PRESERVE_ARTIFACTS) {
    process.stdout.write(`PRESERVED: ${root} and ${runtimeRoot}\n`)
  }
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
      env: { ...process.env, HYPRSHELLD_NESTED_GLASS_DBUS: "1" },
      timeout: 420_000,
      maxBuffer: 32 * 1024 * 1024,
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

if (process.env.HYPRSHELLD_NESTED_GLASS_DBUS !== "1") {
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
