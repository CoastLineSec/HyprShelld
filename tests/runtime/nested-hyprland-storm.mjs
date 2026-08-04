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
  assert.equal(output.transition.envelopeExtent, 44)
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
  ) => {
    mkdirSync(shellConfigRoot, { recursive: true })
    writeFileSync(
      shellConfigPath,
      JSON.stringify({
        version: 2,
      animations: { enabled: false },
        fluidGlass: {
          enabled: globalFluidGlassEnabled,
        },
        dashPanels: {
          nextOrdinal: 2,
          panels: [{
            id: "dash1",
            displayName,
            enabled,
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
    const ping = run([shellExecutable, "ping"], { env: nestedEnvironment })
    assert.equal(ping.status, 0, ping.stderr || ping.stdout)
    assert.equal(JSON.parse(ping.stdout)?.result?.reply, "pong")
    const status = await poll("the HyprShelld primary application", () => {
      if (shell.exitCode !== null || shell.signalCode !== null) {
        throw new Error("HyprShelld exited before becoming reachable")
      }
      const result = run([shellExecutable, "status"], { env: nestedEnvironment })
      if (result.status !== 0) return null
      const parsed = JSON.parse(result.stdout)
      return parsed?.ok &&
        parsed?.result?.bars?.count > 0 &&
        parsed?.result?.hyprland?.available &&
        parsed?.result?.bars?.outputs?.[0]?.workspace?.available
        ? parsed
        : null
    })

    assert.equal(status.result.running, true)
    assert.equal(status.result.fluidGlass.configured, false)
    assert.equal(status.result.fluidGlass.phase, "disabled")
    assert.equal(status.result.fluidGlass.desiredTargets, 0)
    assert.deepEqual(status.result.fluidGlass.drawingOutputs, [])
    assert.equal(status.result.configuration.validity, "defaults")
    assert.equal(status.result.bars.count, 1)
    assert.equal(status.result.bars.glass, 0)
    assert.equal(status.result.bars.neutral, 1)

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


    // ── The visibility storm ─────────────────────────────────────────────
    // Rapid, randomized switching among tiled, maximized and fullscreen —
    // the by-hand sequence that breaks the bar. After every burst the bar
    // must converge: correct state, correct geometry, and the layer surface
    // Hyprland actually shows must sit exactly where the shell claims.
    const STORM_NAMESPACE = "hyprshelld:dash:dash1:WAYLAND-1"
    const seed = Number(process.env.HYPRSHELLD_STORM_SEED ?? Date.now() % 1_000_000)
    let rngState = seed >>> 0
    const rand = () => {
      rngState = (rngState * 1664525 + 1013904223) >>> 0
      return rngState / 2 ** 32
    }
    process.stdout.write(`storm seed ${seed}\n`)

    const layerBoxes = () => {
      const layers = nestedJson(environment, instance, "layers")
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

    const dispatchState = (mode) => {
      const result = nestedCommand(
        environment,
        instance,
        ["dispatch", "fullscreenstate", mode, mode],
      )
      assert.equal(result.status, 0, result.stderr || result.stdout)
    }

    const clientFullscreen = () => {
      const clients = nestedJson(environment, instance, "clients")
      const client = clients.find?.(
        ({ title }) => title === "HyprShelld runtime one",
      )
      return client?.fullscreen ?? null
    }

    const describeObserved = () => {
      const current = shellStatus(nestedEnvironment)
      const output = current?.bars?.outputs?.[0]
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
        monitorRect: output?.geometry?.monitorRect ?? null,
        recreation: output?.recreation ?? null,
        dashComponent:
          current?.components?.find(({ id }) => id === "dash") ?? null,
        layerBoxes: layerBoxes(),
      })
    }

    // The contract under test is exactly the by-hand complaint: whatever
    // state the window actually ends up in, the bar must track it. The
    // dispatch's INTENT is irrelevant — fullscreenstate toggles when it
    // matches the current state, so intent and reality diverge in storms.
    const converge = async (label) => {
      return poll(
        `storm convergence to ${label} (seed ${seed})`,
        () => {
          const reality = clientFullscreen()
          if (reality === null) throw new Error(describeObserved())
          const mode = String(reality)
          const current = shellStatus(nestedEnvironment)
          const output = current?.bars?.outputs?.[0]
          if (!output) throw new Error(describeObserved())
          const boxes = layerBoxes()
          if (mode === "2") {
            const settled =
              output.visibility.state === "hidden" &&
              output.visibility.mapped === false &&
              output.visibility.input === "absent" &&
              output.transition.exclusiveZone === 0 &&
              output.presentation === "hidden" &&
              boxes.length === 0 &&
              nestedJson(
                environment,
                instance,
                "monitors",
              )[0]?.reserved?.[1] === 0
            if (settled) return current
            throw new Error(describeObserved())
          }
          const attachment = mode === "1" ? "attached" : "floating"
          // hyprctl reports the layer surface itself — the full-width
          // envelope anchored to the top edge — while monitorRect is the
          // visible content inside it. A visible bar means: one envelope,
          // parked at the edge (margin restored), at the envelope height the
          // shell reports, with the matching reserved zone.
          const envelope = output.transition?.envelopeExtent ?? 0
          const reserved = nestedJson(
            environment,
            instance,
            "monitors",
          )[0]?.reserved?.[1]
          const settled =
            current.bars.count === 1 &&
            output.visibility.state === "visible" &&
            output.visibility.mapped === true &&
            output.visibility.input === "active" &&
            output.attachment === attachment &&
            output.presentation !== "hidden" &&
            output.recreation === "settled" &&
            boxes.length === 1 &&
            Math.abs(boxes[0].y) <= 1 &&
            Math.abs(boxes[0].h - envelope) <= 1 &&
            reserved === output.transition?.exclusiveZone
          if (settled) return current
          throw new Error(describeObserved())
        },
        15_000,
      )
    }

    // Reference passes: each state must be reachable calmly before storming.
    dispatchState("0")
    await converge("calm floating")
    dispatchState("1")
    await converge("calm attached")
    dispatchState("2")
    await converge("calm hidden")
    dispatchState("0")
    await converge("calm floating again")

    // Randomized bursts. Every burst ends pinned on one of the three states
    // and must converge to it.
    const MODES = ["0", "1", "2"]
    for (let round = 0; round < 8; round += 1) {
      const flips = 12 + Math.floor(rand() * 8)
      for (let flip = 0; flip < flips; flip += 1) {
        dispatchState(MODES[Math.floor(rand() * MODES.length)])
        // Tight enough to land inside layer animations, long enough that
        // some transitions complete — the mix is what breaks by hand.
        await sleep(15 + Math.floor(rand() * 180))
        // Mid-storm invariants: never a second surface, never a lost panel.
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
      const finalMode = MODES[round % MODES.length]
      dispatchState(finalMode)
      await converge(`storm round ${round} after pin ${finalMode}`)
    }

    // The reported by-hand breaker: fullscreen, back to tiled, then straight
    // to maximize — at several speeds.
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

    verifiedNamespace = STORM_NAMESPACE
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
    `PASS: the bar survived the visibility storm on ${verifiedNamespace}\n`,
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
      timeout: 300_000,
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
