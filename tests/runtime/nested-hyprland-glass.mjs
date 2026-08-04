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
  let writeTwoPanels = null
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
    const writePanels = (panels, nextOrdinal = 2) => {
      writeFileSync(
        shellConfigPath,
        JSON.stringify({
          version: 2,
          animations: { enabled: false },
          diagnostics: { level: "debug" },
          fluidGlass: { enabled: true },
          dashPanels: {
            nextOrdinal,
            panels,
          },
        }),
        { mode: 0o600 },
      )
    }
    writeMonitorTarget = (
      monitorTarget,
      floatingGeometry,
      fluidGlassEnabled = true,
      edge = "top",
    ) => {
      writePanels([{
        id: "dash1",
        displayName: "Dash Panel",
        enabled: true,
        edge,
        fluidGlassEnabled,
        monitorTarget,
        ...(floatingGeometry ? { floatingGeometry } : {}),
      }])
    }
    writeTwoPanels = () => writePanels([{
      id: "dash1",
      displayName: "Dash Panel",
      enabled: true,
      edge: "top",
      fluidGlassEnabled: true,
      monitorTarget: { mode: "all" },
    }, {
      id: "dash2",
      displayName: "Dash Panel 2",
      enabled: true,
      edge: "bottom",
      fluidGlassEnabled: true,
      monitorTarget: { mode: "all" },
    }], 3)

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
    assert.equal(capabilities.target_liveness?.rows, true)
    assert.equal(capabilities.target_liveness?.continuous, true)
    assert.equal(capabilities.target_liveness?.session_generation, true)
    assert.equal(capabilities.target_liveness?.output_generation, true)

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

    const originalInstanceId = final.bars.outputs[0].instanceId
    const originalNamespace = final.bars.outputs[0].namespace
    writeMonitorTarget({ mode: "all" }, undefined, false)
    const disablePanelGlass = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      disablePanelGlass.status,
      0,
      disablePanelGlass.stderr || disablePanelGlass.stdout,
    )
    const panelNeutral = await poll(
      "the panel target and renderer resources to retire",
      () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        if (
          status?.bars?.count === 1 &&
          status?.bars?.neutral === 1 &&
          status?.bars?.outputs?.[0]?.fluidGlass?.reason === "panel-disabled" &&
          status?.fluidGlass?.desiredTargets === 0 &&
          pluginStatus.totals.dynamic_targets === 0 &&
          pluginStatus.renderer?.presentations === 0 &&
          pluginStatus.renderer?.capture_resources === 0
        ) {
          return { status, pluginStatus }
        }
        // Report what was actually seen so a timeout names the conjunct that
        // never converged instead of saying only that the poll gave up.
        throw new Error(JSON.stringify({
          neutral: status?.bars?.neutral ?? null,
          presentation: status?.bars?.outputs?.[0]?.presentation ?? null,
          reason: status?.bars?.outputs?.[0]?.fluidGlass?.reason ?? null,
          desiredTargets: status?.fluidGlass?.desiredTargets ?? null,
          drawingOutputs: status?.fluidGlass?.drawingOutputs ?? null,
          phase: status?.fluidGlass?.phase ?? null,
          lastSynchronization:
            status?.fluidGlass?.lastSynchronization ?? null,
          dynamicTargets: pluginStatus.totals.dynamic_targets,
          presentations: pluginStatus.renderer?.presentations,
          captureResources: pluginStatus.renderer?.capture_resources,
        }))
      },
      GLASS_TIMEOUT_MS,
    )
    assert.equal(panelNeutral.status.bars.outputs[0].instanceId, originalInstanceId)
    assert.equal(panelNeutral.status.bars.outputs[0].namespace, originalNamespace)
    assert.equal(panelNeutral.status.bars.outputs[0].fluidGlass.targetId, null)
    assert.equal(panelNeutral.status.bars.panels[0].fluidGlassEnabled, false)
    assert.equal(panelNeutral.status.bars.panels[0].fluidGlassEligible, false)
    // The handoff aggregate left the plugin with the old protocol; its
    // return would mean the retired protocol grew back.
    assert.equal(
      "presentation_handoffs" in panelNeutral.pluginStatus,
      false,
    )

    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "1", "1"],
    )
    const neutralAttached = await poll(
      "the panel to attach without publishing a glass morph",
      () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        return status?.bars?.outputs?.[0]?.attachment === "attached" &&
          status?.bars?.outputs?.[0]?.presentation === "neutral" &&
          status?.bars?.outputs?.[0]?.fluidGlass?.reason === "panel-disabled" &&
          pluginStatus.totals.dynamic_targets === 0
          ? { status, pluginStatus }
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assertAttachedBar(neutralAttached.status.bars.outputs[0])
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    const neutralFloating = await poll(
      "the neutral panel to restore without a glass target",
      () => {
        const status = shellStatus(nestedEnvironment)
        return status?.bars?.outputs?.[0]?.attachment === "floating" &&
          status?.bars?.outputs?.[0]?.presentation === "neutral" &&
          status?.fluidGlass?.desiredTargets === 0
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assertFloatingBar(neutralFloating.bars.outputs[0])

    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "2", "2"],
    )
    await poll("the panel-disabled fullscreen state to unmap immediately", () => {
      const status = shellStatus(nestedEnvironment)
      const output = status?.bars?.outputs?.[0]
      return output?.visibility?.state === "hidden" &&
        output?.visibility?.mapped === false &&
        output?.visibility?.input === "absent" &&
        output?.visibility?.exclusiveZone === 0 &&
        status?.fluidGlass?.desiredTargets === 0
        ? status
        : null
    }, GLASS_TIMEOUT_MS)
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    await poll("the panel-disabled fullscreen exit to restore neutral", () => {
      const status = shellStatus(nestedEnvironment)
      const output = status?.bars?.outputs?.[0]
      return output?.visibility?.state === "visible" &&
        output?.visibility?.mapped === true &&
        output?.presentation === "neutral" &&
        output?.fluidGlass?.reason === "panel-disabled"
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    writeMonitorTarget({ mode: "all" }, undefined, true)
    const enablePanelGlass = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      enablePanelGlass.status,
      0,
      enablePanelGlass.stderr || enablePanelGlass.stdout,
    )
    const glassReenabled = await poll(
      "the re-enabled panel target to reach exact drawn presentation",
      () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        return status?.bars?.outputs?.[0]?.fluidGlass?.mode === "glass" &&
          status?.bars?.glass === 1 &&
          status?.fluidGlass?.desiredTargets === 1 &&
          status?.fluidGlass?.drawingOutputs?.length === 1 &&
          pluginStatus.totals.dynamic_targets === 1 &&
          pluginStatus.readiness.drawn === 1
          ? { status, pluginStatus }
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assert.equal(glassReenabled.status.bars.outputs[0].instanceId, originalInstanceId)
    assert.equal(glassReenabled.status.bars.outputs[0].namespace, originalNamespace)

    writeMonitorTarget({ mode: "all" }, undefined, false)
    const rapidDisable = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(rapidDisable.status, 0, rapidDisable.stderr || rapidDisable.stdout)
    writeMonitorTarget({ mode: "all" }, undefined, true)
    const rapidEnable = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(rapidEnable.status, 0, rapidEnable.stderr || rapidEnable.stdout)
    await poll("rapid panel toggle to settle on current drawn glass", () => {
      const status = shellStatus(nestedEnvironment)
      const pluginStatus = hfgRequest(
        nestedEnvironment,
        nestedInstance,
        "status",
      )
      return status?.bars?.panels?.[0]?.fluidGlassEnabled === true &&
        status?.bars?.outputs?.[0]?.fluidGlass?.mode === "glass" &&
        status?.fluidGlass?.desiredTargets === 1 &&
        status?.fluidGlass?.drawingOutputs?.length === 1 &&
        pluginStatus.totals.dynamic_targets === 1
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "1", "1"],
    )
    const activeAttach = await poll("the active attached bar morph", () => {
      const status = shellStatus(nestedEnvironment)
      const pluginStatus = hfgRequest(
        nestedEnvironment,
        nestedInstance,
        "status",
      )
      const output = status?.bars?.outputs?.[0]
      const observed = {
        attachment: output?.attachment,
        presentation: output?.presentation,
        transitionState: output?.transition?.state,
        envelopeExtent: output?.transition?.envelopeExtent,
        exclusiveZone: output?.transition?.exclusiveZone,
        drawingOutputs: status?.fluidGlass?.drawingOutputs,
        phase: status?.fluidGlass?.phase,
        lastSynchronization: status?.fluidGlass?.lastSynchronization,
        lastErrorCode: status?.fluidGlass?.lastErrorCode,
      }
      // The compositor owns the motion now: changing the panel's geometry moves
      // its layer surface and Hyprland animates that move, so there is no
      // shell-driven morph to observe. What must still hold is the thing the
      // morph protocol existed to protect — the panel reaches its attached
      // geometry WITHOUT ever dropping to the neutral material.
      if (
        observed.attachment === "attached" &&
        observed.presentation === "glass" &&
        observed.envelopeExtent === 44 &&
        observed.exclusiveZone === 44
      ) {
        return { status, pluginStatus }
      }
      // Report what was actually seen, the way the reversed-morph poll below
      // already does. A bare timeout says only that the conjunction never held,
      // which leaves no way to tell a missing morph from a wrong extent.
      throw new Error(
        JSON.stringify({
          expected: {
            attachment: "attached",
            presentation: "glass",
            envelopeExtent: 44,
            exclusiveZone: 44,
          },
          observed,
        }),
      )
    }, GLASS_TIMEOUT_MS)
    assert.equal(
      activeAttach.status.bars.outputs[0].transition.destination.radius,
      0,
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    const reversed = await poll("the reversed floating bar morph", () => {
      const status = shellStatus(nestedEnvironment)
      const pluginStatus = hfgRequest(
        nestedEnvironment,
        nestedInstance,
        "status",
      )
      // Returning to floating is the same property in reverse: the panel gets
      // back to its floating geometry and stays glass throughout.
      const settled = status?.bars?.outputs?.[0]?.attachment === "floating" &&
        status?.bars?.outputs?.[0]?.presentation === "glass" &&
        status?.bars?.outputs?.[0]?.transition?.envelopeExtent === 60 &&
        status?.bars?.outputs?.[0]?.transition?.exclusiveZone === 60 &&
        status?.fluidGlass?.drawingOutputs?.length === 1
      if (settled) return { status, pluginStatus }
      throw new Error(
        JSON.stringify({
          bar: status?.bars?.outputs?.[0] ?? null,
          desiredTargets: status?.fluidGlass?.desiredTargets ?? null,
          drawingOutputs: status?.fluidGlass?.drawingOutputs ?? null,
          readiness: pluginStatus.readiness ?? null,
        }),
      )
    }, GLASS_TIMEOUT_MS)
    assertFloatingBar(reversed.status.bars.outputs[0])

    // The liveness gate: the plugin advertises per-output rows, the shell
    // gates on them, and a storm of republishes must never blink the panel —
    // the row only changes when the renderer's verdict does.
    assert.deepEqual(final.fluidGlass.drawingOutputs, ["WAYLAND-1"])
    for (let round = 0; round < 4; round += 1) {
      writeMonitorTarget(
        { mode: "all" },
        {
          margins: { top: 8, right: 12, bottom: 8, left: 12 },
          roundness: round % 2 === 0 ? 17 : 18,
        },
      )
      const stormReload = run([shellExecutable, "reload"], {
        env: nestedEnvironment,
      })
      assert.equal(
        stormReload.status,
        0,
        stormReload.stderr || stormReload.stdout,
      )
      const sample = shellStatus(nestedEnvironment)
      assert.equal(
        sample?.bars?.outputs?.[0]?.presentation,
        "glass",
        `republish storm round ${round} dropped the panel to neutral`,
      )
      assert.deepEqual(
        sample?.fluidGlass?.drawingOutputs,
        ["WAYLAND-1"],
        `republish storm round ${round} blinked the liveness row`,
      )
    }
    await poll("the storm to settle back on glass", () => {
      const status = shellStatus(nestedEnvironment)
      return status?.bars?.outputs?.[0]?.presentation === "glass" &&
        status?.bars?.outputs?.[0]?.geometry?.cornerRadii?.topLeft === 18
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    const customFloatingGeometry = {
      margins: { top: 4, right: 22, bottom: 10, left: 6 },
      roundness: 7,
    }
    assert.equal(typeof writeMonitorTarget, "function")
    writeMonitorTarget({ mode: "all" }, customFloatingGeometry)
    const customReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      customReload.status,
      0,
      customReload.stderr || customReload.stdout,
    )
    const customReloadActive = await poll(
      "the custom geometry reload morph to remain glass",
      () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        // A geometry reload moves the surface; the compositor animates it.
        // The property under test is that the panel never drops to neutral
        // while that happens.
        // Wait for the reloaded radius to actually be in effect, not just for
        // the panel to be glass — otherwise this returns on the frame before
        // the reload lands and asserts against the old geometry.
        return status?.bars?.outputs?.[0]?.presentation === "glass" &&
          status?.bars?.neutral === 0 &&
          status?.bars?.outputs?.[0]?.transition?.destination?.radius === 7
          ? { status, pluginStatus }
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assert.equal(
      customReloadActive.status.bars.outputs[0].transition.destination.radius,
      7,
    )
    const customSettled = await poll(
      "custom glass geometry to settle",
      () => {
        const status = shellStatus(nestedEnvironment)
        const output = status?.bars?.outputs?.[0]
        return          output?.presentation === "glass" &&
          output?.geometry?.margins?.left === 6 &&
          output?.geometry?.margins?.right === 22 &&
          output?.geometry?.cornerRadii?.topLeft === 7
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assert.deepEqual(
      customSettled.bars.panels[0].floatingGeometry,
      customFloatingGeometry,
    )
    assert.equal(customSettled.bars.outputs[0].geometry.reservedExtent, 58)
    assert.deepEqual(
      customSettled.bars.outputs[0].geometry.monitorRect,
      { x: 6, y: 4, width: 1252, height: 44 },
    )

    writeMonitorTarget(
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
    await poll("invalid glass geometry reload to preserve current geometry", () => {
      const status = shellStatus(nestedEnvironment)
      return status?.configuration?.validity === "invalid" &&
        status?.bars?.outputs?.[0]?.geometry?.margins?.left === 6 &&
        status?.bars?.outputs?.[0]?.presentation === "glass"
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    writeMonitorTarget({ mode: "all" })
    const defaultGeometryReload = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      defaultGeometryReload.status,
      0,
      defaultGeometryReload.stderr || defaultGeometryReload.stdout,
    )
    await poll("default glass geometry to settle again", () => {
      const status = shellStatus(nestedEnvironment)
      const output = status?.bars?.outputs?.[0]
      return        output?.presentation === "glass" &&
        output?.geometry?.margins?.left === 12 &&
        output?.geometry?.cornerRadii?.topLeft === 18
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    const monitorWidth = nestedMonitorMode.width
    const monitorHeight = nestedMonitorMode.height
    const edgeGeometry = {
      top: {
        orientation: "horizontal",
        anchors: ["top", "left", "right"],
        floating: { x: 12, y: 8, width: monitorWidth - 24, height: 44 },
        attached: { x: 0, y: 0, width: monitorWidth, height: 44 },
        reserved: 60,
      },
      bottom: {
        orientation: "horizontal",
        anchors: ["bottom", "left", "right"],
        floating: {
          x: 12,
          y: monitorHeight - 52,
          width: monitorWidth - 24,
          height: 44,
        },
        attached: {
          x: 0,
          y: monitorHeight - 44,
          width: monitorWidth,
          height: 44,
        },
        reserved: 60,
      },
      left: {
        orientation: "vertical",
        anchors: ["left", "top", "bottom"],
        floating: {
          x: 12,
          y: 8,
          width: 44,
          height: monitorHeight - 16,
        },
        attached: { x: 0, y: 0, width: 44, height: monitorHeight },
        reserved: 68,
      },
      right: {
        orientation: "vertical",
        anchors: ["right", "top", "bottom"],
        floating: {
          x: monitorWidth - 56,
          y: 8,
          width: 44,
          height: monitorHeight - 16,
        },
        attached: {
          x: monitorWidth - 44,
          y: 0,
          width: 44,
          height: monitorHeight,
        },
        reserved: 68,
      },
    }
    for (const edge of ["bottom", "left", "right", "top"]) {
      writeMonitorTarget({ mode: "all" }, undefined, true, edge)
      const edgeReload = run([shellExecutable, "reload"], {
        env: nestedEnvironment,
      })
      assert.equal(
        edgeReload.status,
        0,
        edgeReload.stderr || edgeReload.stdout,
      )
      const placed = await poll(`${edge} edge glass target to draw`, () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        const output = status?.bars?.outputs?.[0]
        return output?.edge === edge &&
          output?.orientation === edgeGeometry[edge].orientation &&
          output?.recreation === "settled" &&
          output?.presentation === "glass" &&
          status?.fluidGlass?.drawingOutputs?.length === 1 &&
          pluginStatus.totals.dynamic_targets === 1 &&
          pluginStatus.readiness.drawn === 1
          ? { status, pluginStatus }
          : null
      }, GLASS_TIMEOUT_MS)
      const floatingOutput = placed.status.bars.outputs[0]
      assert.equal(floatingOutput.instanceId, originalInstanceId)
      assert.equal(floatingOutput.namespace, originalNamespace)
      assert.deepEqual(
        floatingOutput.geometry.anchors,
        edgeGeometry[edge].anchors,
      )
      assert.deepEqual(
        floatingOutput.geometry.monitorRect,
        edgeGeometry[edge].floating,
      )
      assert.equal(
        floatingOutput.geometry.reservedExtent,
        edgeGeometry[edge].reserved,
      )
      assertLayerEnvelope(
        nestedEnvironment,
        nestedInstance,
        floatingOutput.namespace,
        edgeGeometry[edge].orientation,
        edgeGeometry[edge].reserved,
        `${edge} floating`,
      )

      checkedHyprctl(
        nestedEnvironment,
        nestedInstance,
        ["dispatch", "fullscreenstate", "1", "1"],
      )
      const activeEdgeAttach = await poll(
        `${edge} attachment morph to use its coordinate contract`,
        () => {
          const status = shellStatus(nestedEnvironment)
          const output = status?.bars?.outputs?.[0]
          // Every edge attaches and stays glass. The coordinate space of a
          // shell-driven morph is no longer a thing that exists.
          return output?.edge === edge &&
            output?.attachment === "attached" &&
            output?.presentation === "glass"
            ? status
            : null
        },
        GLASS_TIMEOUT_MS,
      )
      assert.equal(activeEdgeAttach.bars.neutral, 0)
      const attachedEdge = await poll(`${edge} attachment to settle`, () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        const output = status?.bars?.outputs?.[0]
        return output?.edge === edge &&
          output?.attachment === "attached" &&
          output?.presentation === "glass"
          ? { status, pluginStatus }
          : null
      }, GLASS_TIMEOUT_MS)
      assert.deepEqual(
        attachedEdge.status.bars.outputs[0].geometry.monitorRect,
        edgeGeometry[edge].attached,
      )
      assert.equal(
        attachedEdge.status.bars.outputs[0].geometry.reservedExtent,
        44,
      )
      assertLayerEnvelope(
        nestedEnvironment,
        nestedInstance,
        attachedEdge.status.bars.outputs[0].namespace,
        edgeGeometry[edge].orientation,
        44,
        `${edge} attached`,
      )
      assert.deepEqual(
        new Set(Object.values(
          attachedEdge.status.bars.outputs[0].geometry.cornerRadii,
        )),
        new Set([0]),
      )

      checkedHyprctl(
        nestedEnvironment,
        nestedInstance,
        ["dispatch", "fullscreenstate", "0", "0"],
      )
      const restoredEdge = await poll(`${edge} restore morph to settle`, () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        const output = status?.bars?.outputs?.[0]
        return output?.edge === edge &&
          output?.attachment === "floating" &&
          output?.presentation === "glass"
          ? status
          : null
      }, GLASS_TIMEOUT_MS)
      assert.deepEqual(
        restoredEdge.bars.outputs[0].geometry.monitorRect,
        edgeGeometry[edge].floating,
      )

      checkedHyprctl(
        nestedEnvironment,
        nestedInstance,
        ["dispatch", "fullscreenstate", "2", "2"],
      )
      const hiddenEdge = await poll(
        `${edge} fullscreen hide to release all mapped resources`,
        () => {
          const status = shellStatus(nestedEnvironment)
          const pluginStatus = hfgRequest(
            nestedEnvironment,
            nestedInstance,
            "status",
          )
          const output = status?.bars?.outputs?.[0]
          return output?.edge === edge &&
            output?.visibility?.state === "hidden" &&
            output?.visibility?.mapped === false &&
            output?.visibility?.input === "absent" &&
            output?.visibility?.exclusiveZone === 0 &&
            output?.presentation === "hidden" &&
            status?.bars?.hidden === 1 &&
            status?.fluidGlass?.desiredTargets === 0 &&
            pluginStatus.totals.dynamic_targets === 0 &&
            pluginStatus.renderer.presentations === 0 &&
            pluginStatus.renderer.capture_resources === 0 &&
            pluginStatus.visibility_transitions === undefined
            ? { status, pluginStatus }
            : null
        },
        GLASS_TIMEOUT_MS,
      )
      assert.equal(hiddenEdge.status.bars.neutral, 0)
      const hiddenLayerState = JSON.parse(
        checkedHyprctl(
          nestedEnvironment,
          nestedInstance,
          ["-j", "layers"],
        ).stdout,
      )
      assert.equal(
        collectStrings(hiddenLayerState).includes(originalNamespace),
        false,
        `${edge} hidden panel retained a layer namespace`,
      )

      checkedHyprctl(
        nestedEnvironment,
        nestedInstance,
        ["dispatch", "fullscreenstate", "0", "0"],
      )
      const revealedEdge = await poll(
        `${edge} reveal to settle on drawn glass`,
        () => {
          const status = shellStatus(nestedEnvironment)
          const pluginStatus = hfgRequest(
            nestedEnvironment,
            nestedInstance,
            "status",
          )
          const output = status?.bars?.outputs?.[0]
          return output?.edge === edge &&
            output?.visibility?.state === "visible" &&
            output?.visibility?.mapped === true &&
            output?.visibility?.input === "active" &&
            output?.presentation === "glass" &&
            status?.fluidGlass?.drawingOutputs?.length === 1 &&
            pluginStatus.totals.dynamic_targets === 1
            ? { status, pluginStatus }
            : null
        },
        GLASS_TIMEOUT_MS,
      )
      assert.deepEqual(
        revealedEdge.status.bars.outputs[0].geometry.monitorRect,
        edgeGeometry[edge].floating,
      )
      assertLayerEnvelope(
        nestedEnvironment,
        nestedInstance,
        revealedEdge.status.bars.outputs[0].namespace,
        edgeGeometry[edge].orientation,
        edgeGeometry[edge].reserved,
        `${edge} revealed`,
      )
    }

    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "2", "2"],
    )
    await sleep(80)
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    await poll("rapid fullscreen reversal to settle without stale state", () => {
      const status = shellStatus(nestedEnvironment)
      const pluginStatus = hfgRequest(
        nestedEnvironment,
        nestedInstance,
        "status",
      )
      const output = status?.bars?.outputs?.[0]
      return output?.visibility?.state === "visible" &&
        output?.visibility?.mapped === true &&
        output?.visibility?.input === "active" &&
        output?.presentation === "glass" &&
        pluginStatus.totals.dynamic_targets === 1 &&
        pluginStatus.visibility_transitions === undefined
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    // A reveal that has to build a new layer surface must win a race against
    // the compositor mapping it before the glass transition can anchor to a
    // first successful draw. Holding the hidden surface for a grace period is
    // what removes that race, so prove the surface is really retained and that
    // a reveal inside the window animates instead of snapping in neutral.
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "2", "2"],
    )
    const retained = await poll(
      "the hidden panel to retain its surface for the grace period",
      () => {
        const status = shellStatus(nestedEnvironment)
        const output = status?.bars?.outputs?.[0]
        // The slide-out is the same surface leaving: its target stays
        // published and the output keeps reporting drawing, so the glass
        // rides the compositor animation instead of popping to neutral.
        return output?.visibility?.state === "hidden-grace" &&
          output?.visibility?.retention === "grace" &&
          output?.visibility?.mapped === true &&
          output?.presentation === "hidden" &&
          status?.fluidGlass?.desiredTargets === 1 &&
          status?.fluidGlass?.drawingOutputs?.length === 1
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assert.equal(
      retained.bars.outputs[0].visibility.exclusiveZone,
      0,
      "a hidden panel must reserve no space even while its surface is retained",
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    const gracedReveal = await poll(
      "a reveal inside the grace window to run its glass transition",
      () => {
        const status = shellStatus(nestedEnvironment)
        const output = status?.bars?.outputs?.[0]
        return output?.visibility?.state === "visible" &&
          output?.visibility?.retention === "live" &&
          output?.visibility?.input === "active" &&
          output?.presentation === "glass" &&
          status?.fluidGlass?.drawingOutputs?.length === 1
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assert.equal(
      gracedReveal.bars.outputs[0].visibility.retention,
      "live",
      "a reveal from a retained surface must reclaim it, not rebuild it",
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "2", "2"],
    )
    await poll("the retained surface to be released once it stays hidden", () => {
      const status = shellStatus(nestedEnvironment)
      const output = status?.bars?.outputs?.[0]
      return output?.visibility?.retention === "released" &&
        output?.visibility?.mapped === false &&
        output?.visibility?.input === "absent"
        ? status
        : null
    }, GLASS_TIMEOUT_MS)
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    await poll("the released surface to reveal with glass again", () => {
      const status = shellStatus(nestedEnvironment)
      const output = status?.bars?.outputs?.[0]
      return output?.visibility?.state === "visible" &&
        output?.visibility?.mapped === true &&
        output?.presentation === "glass" &&
        status?.fluidGlass?.drawingOutputs?.length === 1
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    const createSecondOutput = checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["output", "create", "headless", "HyprShelld-GLASS-SECOND"],
    )
    assert.equal(createSecondOutput.status, 0)
    const secondMonitor = await poll("the second glass output", () => {
      const monitors = JSON.parse(
        checkedHyprctl(
          nestedEnvironment,
          nestedInstance,
          ["-j", "monitors"],
        ).stdout,
      )
      return monitors.find(({ name }) => name !== "WAYLAND-1") ?? null
    })
    const secondConnector = secondMonitor.name
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      [
        "keyword",
        "monitor",
        `${secondConnector},preferred,auto,1,transform,3`,
      ],
    )
    await poll("the second glass output to use transform 3", () => {
      const monitors = JSON.parse(
        checkedHyprctl(
          nestedEnvironment,
          nestedInstance,
          ["-j", "monitors"],
        ).stdout,
      )
      const transformed = monitors.find(
        ({ name }) => name === secondConnector,
      )
      return transformed?.transform === 3 ? transformed : null
    })
    await poll("both Dash layer surfaces to map to their outputs", () => {
      const layerStatus = JSON.parse(
        checkedHyprctl(
          nestedEnvironment,
          nestedInstance,
          ["-j", "layers"],
        ).stdout,
      )
      const namespaces = dashLayersByOutput(layerStatus)
      return namespaces["WAYLAND-1"]?.includes(
        "hyprshelld:dash:dash1:WAYLAND-1",
      ) &&
        namespaces[secondConnector]?.includes(
          `hyprshelld:dash:dash1:${secondConnector}`,
        )
        ? namespaces
        : null
    })
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focusmonitor", secondConnector],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "workspace", "2"],
    )
    secondaryClientWindow = spawn("gjs", ["-m", clientPath], {
      cwd: root,
      detached: true,
      env: {
        ...nestedEnvironment,
        HYPRSHELLD_RUNTIME_CLIENT_ID:
          "io.github.coastlinesec.hyprshelld.runtime.glass.secondary",
        HYPRSHELLD_RUNTIME_CLIENT_TITLE: "HyprShelld glass runtime secondary",
      },
      stdio: "ignore",
    })
    await poll("the secondary glass test client", () => {
      if (
        secondaryClientWindow.exitCode !== null ||
        secondaryClientWindow.signalCode !== null
      ) {
        throw new Error("secondary glass test client exited")
      }
      const clients = JSON.parse(
        checkedHyprctl(
          nestedEnvironment,
          nestedInstance,
          ["-j", "clients"],
        ).stdout,
      )
      return clients.some(
        ({ title }) => title === "HyprShelld glass runtime secondary",
      )
        ? true
        : null
    })
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focuswindow", "title:HyprShelld glass runtime secondary"],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "movewindow", `mon:${secondConnector}`],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focusmonitor", secondConnector],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focuswindow", "title:HyprShelld glass runtime secondary"],
    )
    await poll("both all-targeted generations to be accepted", () => {
      const status = shellStatus(nestedEnvironment)
      const pluginStatus = hfgRequest(
        nestedEnvironment,
        nestedInstance,
        "status",
      )
      return status?.bars?.count === 2 &&
        status?.fluidGlass?.desiredTargets === 2 &&
        pluginStatus.totals.dynamic_targets === 2 &&
        pluginStatus.readiness.accepted === 2
        ? true
        : null
    }, GLASS_TIMEOUT_MS)
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focuswindow", "title:HyprShelld glass runtime"],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "moveactive", "1", "0"],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "moveactive", "-1", "0"],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focuswindow", "title:HyprShelld glass runtime secondary"],
    )
    const allPublished = await poll(
      "both all-targeted bars and plugin targets",
      () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        if (
          status?.bars?.count === 2 &&
          status?.fluidGlass?.desiredTargets === 2 &&
          status?.fluidGlass?.drawingOutputs?.length === 2 &&
          status?.bars?.outputs?.every(
            ({ presentation }) => presentation === "glass",
          ) &&
          pluginStatus.totals.dynamic_targets === 2 &&
          pluginStatus.readiness.drawn === 2
        ) {
          return { status, pluginStatus }
        }
        throw new Error(JSON.stringify({
          outputs: status?.bars?.outputs?.map((output) => ({
            connector: output.connector,
            targetId: output.targetId,
            presentation: output.presentation,
            fluidGlass: output.fluidGlass,
            visibility: output.visibility,
          })),
          fluidGlass: status?.fluidGlass,
          plugin: {
            generation: pluginStatus?.session?.generation,
            readiness: pluginStatus?.readiness,
            targets: pluginStatus?.targets,
            presentations: pluginStatus?.presentations,
            totals: pluginStatus?.totals,
          },
          layers: dashLayersByOutput(JSON.parse(
            checkedHyprctl(
              nestedEnvironment,
              nestedInstance,
              ["-j", "layers"],
            ).stdout,
          )),
        }))
      },
      GLASS_TIMEOUT_MS,
    )
    assert.deepEqual(
      allPublished.status.bars.panels[0].monitorTarget.resolvedConnectors,
      [secondConnector, "WAYLAND-1"].sort(),
    )
    assert.deepEqual(
      allPublished.status.bars.panels[0].runtimeInstanceIds,
      [
        `dash1@${secondConnector}`,
        "dash1@WAYLAND-1",
      ].sort(),
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "2", "2"],
    )
    await poll(
      "authoritative fullscreen state on only the secondary workspace",
      () => {
        const monitors = JSON.parse(
          checkedHyprctl(
            nestedEnvironment,
            nestedInstance,
            ["-j", "monitors"],
          ).stdout,
        )
        const clients = JSON.parse(
          checkedHyprctl(
            nestedEnvironment,
            nestedInstance,
            ["-j", "clients"],
          ).stdout,
        )
        const primary = monitors.find(({ name }) => name === "WAYLAND-1")
        const secondary = monitors.find(
          ({ name }) => name === secondConnector,
        )
        const client = clients.find(
          ({ title }) => title === "HyprShelld glass runtime secondary",
        )
        if (
          primary?.activeWorkspace?.id !== secondary?.activeWorkspace?.id &&
          client?.workspace?.id === secondary?.activeWorkspace?.id &&
          client?.fullscreen === 2
        ) {
          return { primary, secondary, client }
        }
        throw new Error(JSON.stringify({
          monitors: monitors.map(({ name, activeWorkspace }) => ({
            name,
            activeWorkspace,
          })),
          client: client
            ? {
                monitor: client.monitor,
                workspace: client.workspace,
                fullscreen: client.fullscreen,
              }
            : null,
        }))
      },
      GLASS_TIMEOUT_MS,
    )
    const independentHide = await poll(
      "fullscreen to hide the secondary monitor panel",
      () => {
        const status = shellStatus(nestedEnvironment)
        const hidden = status?.bars?.outputs?.find(
          ({ connector }) => connector === secondConnector,
        )
        return status?.bars?.count === 2 &&
          hidden?.visibility?.state === "hidden" &&
          hidden?.visibility?.mapped === false
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focuswindow", "title:HyprShelld glass runtime"],
    )
    const independentStable = await poll(
      "the primary monitor panel to remain stable",
      () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        const stable = status?.bars?.outputs?.find(
          ({ connector }) => connector === "WAYLAND-1",
        )
        if (
          stable?.workspaceState === "normal" &&
          stable?.visibility?.state === "visible" &&
          stable?.visibility?.mapped === true &&
          stable?.presentation === "glass"
        ) {
          return status
        }
        throw new Error(JSON.stringify({
          stable: stable
            ? {
                workspaceState: stable.workspaceState,
                visibility: stable.visibility,
                presentation: stable.presentation,
                glass: stable.glass,
              }
            : null,
          fluidGlass: status?.fluidGlass,
          plugin: {
            generation: pluginStatus?.session?.generation,
            readiness: pluginStatus?.readiness,
            targets: pluginStatus?.targets,
            totals: pluginStatus?.totals,
          },
        }))
      },
      GLASS_TIMEOUT_MS,
    )
    assert.equal(independentHide.bars.hidden, 1)
    assert.equal(independentStable.bars.glass, 1)
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focuswindow", "title:HyprShelld glass runtime secondary"],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    await poll("the secondary panel to reveal independently", () => {
      const status = shellStatus(nestedEnvironment)
      return status?.bars?.outputs?.every(
        (output) =>
          output.visibility?.state === "visible" &&
          output.visibility?.mapped === true &&
          output.presentation === "glass",
      )
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    for (let index = 0; index < 20; index += 1) {
      checkedHyprctl(
        nestedEnvironment,
        nestedInstance,
        ["dispatch", "fullscreenstate", "2", "2"],
      )
      await sleep(15)
      checkedHyprctl(
        nestedEnvironment,
        nestedInstance,
        ["dispatch", "fullscreenstate", "0", "0"],
      )
      await sleep(15)
      const status = shellStatus(nestedEnvironment)
      const stable = status?.bars?.outputs?.find(
        ({ connector }) => connector === "WAYLAND-1",
      )
      assert.equal(
        stable?.presentation,
        "glass",
        `rapid secondary fullscreen toggle ${index + 1} revoked primary glass`,
      )
    }
    await poll("rapid multi-output fullscreen toggles to settle", () => {
      const status = shellStatus(nestedEnvironment)
      const pluginStatus = hfgRequest(
        nestedEnvironment,
        nestedInstance,
        "status",
      )
      return status?.bars?.outputs?.every(
        (output) =>
          output.visibility?.state === "visible" &&
          output.visibility?.mapped === true &&
          output.presentation === "glass",
      ) &&
          status?.fluidGlass?.drawingOutputs?.length === 2 &&
          pluginStatus.readiness?.drawn === 2
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    assert.equal(typeof writeMonitorTarget, "function")
    writeMonitorTarget({
      mode: "selected",
      connectors: [secondConnector],
    })
    const selectSecondary = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      selectSecondary.status,
      0,
      selectSecondary.stderr || selectSecondary.stdout,
    )
    const secondaryOnly = await poll(
      "the selected secondary target to remain drawn",
      () => {
        const status = shellStatus(nestedEnvironment)
        return status?.bars?.count === 1 &&
          status?.bars?.outputs?.[0]?.connector === secondConnector &&
          status?.bars?.glass === 1 &&
          status?.fluidGlass?.desiredTargets === 1 &&
          status?.fluidGlass?.drawingOutputs?.length === 1
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assert.deepEqual(secondaryOnly.bars.panels[0].monitorTarget, {
      mode: "selected",
      configuredConnectors: [secondConnector],
      resolvedConnectors: [secondConnector],
      unresolvedConnectors: [],
    })
    assert.deepEqual(
      secondaryOnly.bars.panels[0].runtimeInstanceIds,
      [`dash1@${secondConnector}`],
    )
    const secondaryOnlyPluginStatus = hfgRequest(
      nestedEnvironment,
      nestedInstance,
      "status",
    )
    assert.equal(secondaryOnlyPluginStatus.totals.dynamic_targets, 1)
    assert.equal(secondaryOnlyPluginStatus.readiness.drawn, 1)

    writeMonitorTarget({
      mode: "selected",
      connectors: ["HyprShelld-DISCONNECTED"],
    })
    const selectDisconnected = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      selectDisconnected.status,
      0,
      selectDisconnected.stderr || selectDisconnected.stdout,
    )
    const noMatchingTarget = await poll(
      "the disconnected target to publish no fallback",
      () => {
        const status = shellStatus(nestedEnvironment)
        return status?.bars?.count === 0 &&
          status?.fluidGlass?.desiredTargets === 0 &&
          status?.bars?.panels?.[0]?.monitorTarget
            ?.unresolvedConnectors?.[0] === "HyprShelld-DISCONNECTED"
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assert.deepEqual(noMatchingTarget.bars.panels[0].runtimeInstanceIds, [])
    const noTargetPluginStatus = hfgRequest(
      nestedEnvironment,
      nestedInstance,
      "status",
    )
    assert.equal(noTargetPluginStatus.totals.dynamic_targets, 0)

    writeMonitorTarget({
      mode: "selected",
      connectors: [secondConnector],
    })
    const restoreSecond = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      restoreSecond.status,
      0,
      restoreSecond.stderr || restoreSecond.stdout,
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focusmonitor", secondConnector],
    )
    const restoredSecondary = await poll(
      "the selected secondary target to be drawn",
      () => {
        const status = shellStatus(nestedEnvironment)
        return status?.bars?.count === 1 &&
          status?.bars?.outputs?.[0]?.instanceId ===
            `dash1@${secondConnector}` &&
          status?.bars?.glass === 1 &&
          status?.fluidGlass?.drawingOutputs?.length === 1
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assert.equal(
      restoredSecondary.bars.panels[0].runtimeInstanceIds[0],
      `dash1@${secondConnector}`,
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["output", "remove", secondConnector],
    )
    const disconnectedSecondary = await poll(
      "the selected secondary output to disconnect without fallback",
      () => {
        const status = shellStatus(nestedEnvironment)
        return status?.bars?.count === 0 &&
          status?.fluidGlass?.desiredTargets === 0 &&
          status?.bars?.panels?.[0]?.monitorTarget
            ?.unresolvedConnectors?.[0] === secondConnector
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assert.deepEqual(
      disconnectedSecondary.bars.panels[0].runtimeInstanceIds,
      [],
    )
    assert.equal(
      hfgRequest(nestedEnvironment, nestedInstance, "status")
        .totals.dynamic_targets,
      0,
    )

    writeMonitorTarget({
      mode: "selected",
      connectors: ["WAYLAND-1"],
    })
    const restorePrimary = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(
      restorePrimary.status,
      0,
      restorePrimary.stderr || restorePrimary.stdout,
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focuswindow", "title:HyprShelld glass runtime"],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "movewindow", "mon:WAYLAND-1"],
    )
    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "focusmonitor", "WAYLAND-1"],
    )
    await poll("the selected primary target to be redrawn", () => {
      const status = shellStatus(nestedEnvironment)
      return status?.bars?.count === 1 &&
        status?.bars?.outputs?.[0]?.instanceId === "dash1@WAYLAND-1" &&
        status?.bars?.glass === 1 &&
        status?.fluidGlass?.drawingOutputs?.length === 1
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "1", "1"],
    )
    const attached = await poll("the square attached bar to be drawn", () => {
      const status = shellStatus(nestedEnvironment)
      return status?.bars?.outputs?.[0]?.attachment === "attached" &&
        status?.bars?.outputs?.[0]?.presentation === "glass" &&
        status?.fluidGlass?.drawingOutputs?.length === 1
        ? status
        : null
    }, GLASS_TIMEOUT_MS)
    assertAttachedBar(attached.bars.outputs[0])
    const nestedMonitors = checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["-j", "monitors"],
    )
    assert.equal(
      JSON.parse(nestedMonitors.stdout).find(
        ({ name }) => name === "WAYLAND-1",
      ).reserved[1],
      44,
    )
    const attachedPluginStatus = hfgRequest(
      nestedEnvironment,
      nestedInstance,
      "status",
    )
    assert.equal(attachedPluginStatus.readiness.drawn, 1)
    assert.equal(attachedPluginStatus.totals.dynamic_targets, 1)
    // No handoff exists any more: the attach is a compositor-animated
    // surface move under a level-triggered gate, and the aggregate itself
    // left the wire with the retired protocol.
    assert.equal(
      "presentation_handoffs" in attachedPluginStatus,
      false,
      "an attach must not surface a presentation handoff aggregate",
    )

    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    const floatingAgain = await poll(
      "the restored floating bar to stay glass through the move",
      () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        return status?.bars?.outputs?.[0]?.attachment === "floating" &&
          status?.bars?.outputs?.[0]?.presentation === "glass" &&
          status?.fluidGlass?.drawingOutputs?.length === 1 &&
          pluginStatus.readiness?.drawn === 1
          ? { status, pluginStatus }
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assertFloatingBar(floatingAgain.status.bars.outputs[0])

    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "1", "1"],
    )
    const attachedAgain = await poll(
      "the repeated attached bar to stay glass through the move",
      () => {
        const status = shellStatus(nestedEnvironment)
        const pluginStatus = hfgRequest(
          nestedEnvironment,
          nestedInstance,
          "status",
        )
        return status?.bars?.outputs?.[0]?.attachment === "attached" &&
          status?.bars?.outputs?.[0]?.presentation === "glass" &&
          status?.fluidGlass?.drawingOutputs?.length === 1 &&
          pluginStatus.readiness?.drawn === 1
          ? { status, pluginStatus }
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assertAttachedBar(attachedAgain.status.bars.outputs[0])

    unloadVerifiedPlugin(
      nestedEnvironment,
      nestedInstance,
      build.artifact,
    )
    pluginLoaded = false

    const lost = await poll("neutral fallback after nested plugin loss", () => {
      const status = shellStatus(nestedEnvironment)
      return status &&
        status.fluidGlass.drawingOutputs.length === 0 &&
        status.bars.glass === 0 &&
        status.bars.neutral === 1
        ? status
        : null
    })
    assert.deepEqual(lost.fluidGlass.drawingOutputs, [])
    assert.notEqual(lost.fluidGlass.lastErrorCode, null)
    assertAttachedBar(lost.bars.outputs[0])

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
    const recovered = await poll("fresh session and redrawn target after reload", () => {
      const status = shellStatus(nestedEnvironment)
      if (!status ||
          status.fluidGlass.drawingOutputs?.length !== 1 ||
          status.bars.glass !== 1) {
        return null
      }
      const pluginStatus = hfgRequest(
        nestedEnvironment,
        nestedInstance,
        "status",
      )
      if (pluginStatus.totals.sessions !== 1 ||
          pluginStatus.totals.dynamic_targets !== 1 ||
          pluginStatus.readiness.drawn !== 1) {
        return null
      }
      return { status, pluginStatus }
    }, GLASS_TIMEOUT_MS)
    secondOwner = recovered.pluginStatus.sessions[0].owner
    assert.notEqual(secondOwner, firstOwner)
    assert.equal(recovered.status.fluidGlass.activeGeneration, 1)
    assert.equal(recovered.status.bars.outputs[0].workspace.available, true)
    assert.equal(recovered.status.bars.clock.available, true)
    assertAttachedBar(recovered.status.bars.outputs[0])

    checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["dispatch", "fullscreenstate", "0", "0"],
    )
    const floatingAfterReload = await poll(
      "the restored rounded bar to be drawn",
      () => {
        const status = shellStatus(nestedEnvironment)
        return status?.bars?.outputs?.[0]?.attachment === "floating" &&
          status?.bars?.outputs?.[0]?.presentation === "glass" &&
          status?.fluidGlass?.drawingOutputs?.length === 1
          ? status
          : null
      },
      GLASS_TIMEOUT_MS,
    )
    assertFloatingBar(floatingAfterReload.bars.outputs[0])
    const restoredMonitors = checkedHyprctl(
      nestedEnvironment,
      nestedInstance,
      ["-j", "monitors"],
    )
    assert.equal(
      JSON.parse(restoredMonitors.stdout).find(
        ({ name }) => name === "WAYLAND-1",
      ).reserved[1],
      60,
    )

    writeTwoPanels()
    const addSecond = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(addSecond.status, 0, addSecond.stderr || addSecond.stdout)
    const twoPanels = await poll("two exact drawn panel targets on one output", () => {
      const status = shellStatus(nestedEnvironment)
      if (
        status?.bars?.count !== 2 ||
        status?.bars?.glass !== 2 ||
        status?.fluidGlass?.desiredTargets !== 2 ||
        status?.fluidGlass?.targetLiveness !== true ||
        status?.fluidGlass?.drawingTargets?.length !== 2
      ) return null
      const pluginStatus = hfgRequest(
        nestedEnvironment,
        nestedInstance,
        "status",
      )
      if (
        pluginStatus.target_liveness?.length !== 2 ||
        !pluginStatus.target_liveness.every((target) =>
          target.presentations.length === 1 &&
          target.presentations[0].drawing === true
        )
      ) return null
      return { status, pluginStatus }
    }, GLASS_TIMEOUT_MS)
    assert.deepEqual(twoPanels.status.fluidGlass.drawingTargets, [
      "dash-dash1-WAYLAND-1",
      "dash-dash2-WAYLAND-1",
    ])
    assert.deepEqual(
      twoPanels.status.bars.outputs.map(({ instanceId }) => instanceId).sort(),
      ["dash1@WAYLAND-1", "dash2@WAYLAND-1"],
    )

    writeMonitorTarget({ mode: "all" })
    const removeSecond = run([shellExecutable, "reload"], {
      env: nestedEnvironment,
    })
    assert.equal(removeSecond.status, 0, removeSecond.stderr || removeSecond.stdout)
    await poll("the second exact target to retire", () => {
      const status = shellStatus(nestedEnvironment)
      return status?.bars?.count === 1 &&
          status?.bars?.glass === 1 &&
          status?.fluidGlass?.desiredTargets === 1 &&
          status?.fluidGlass?.drawingTargets?.length === 1
        ? status
        : null
    }, GLASS_TIMEOUT_MS)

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
    `PASS: HyprFluidGlass ${build.pluginVersion} ${build.pluginCommit.slice(0, 12)} ` +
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
      timeout: 1_200_000,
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
