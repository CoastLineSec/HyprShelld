import assert from "node:assert/strict"
import { spawn, spawnSync } from "node:child_process"
import {
  accessSync,
  chmodSync,
  closeSync,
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

const projectRoot = dirname(dirname(dirname(fileURLToPath(import.meta.url))))
const shellExecutable = join(projectRoot, "build", "hgs")
const REQUIRED_TOOLS = ["Hyprland", "hyprctl", "dbus-run-session", "gdbus"]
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
  return run(argv, {
    env: { ...environment, HYPRLAND_INSTANCE_SIGNATURE: instance },
  })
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
      "io.github.coastlinesec.hgs",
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
    "hgs.stdout.log",
    "hgs.stderr.log",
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
    throw new Error("build/hgs does not exist; run npm run bundle first")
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
  const root = mkdtempSync("/tmp/hgs-")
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
  const hgsStdoutPath = join(root, "hgs.stdout.log")
  const hgsStderrPath = join(root, "hgs.stderr.log")
  const stdoutFd = openSync(stdoutPath, "w", 0o600)
  const stderrFd = openSync(stderrPath, "w", 0o600)
  const hgsStdoutFd = openSync(hgsStdoutPath, "w", 0o600)
  const hgsStderrFd = openSync(hgsStderrPath, "w", 0o600)
  let compositor = null
  let shell = null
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
    shell = spawn(shellExecutable, [], {
      cwd: projectRoot,
      detached: true,
      env: nestedEnvironment,
      stdio: ["ignore", hgsStdoutFd, hgsStderrFd],
    })
    await poll("the HGS application bus name", () => {
      if (shell.exitCode !== null || shell.signalCode !== null) {
        throw new Error("HGS exited before registering its application bus name")
      }
      return applicationNameOwned(nestedEnvironment)
    })
    const ping = run([shellExecutable, "ping"], { env: nestedEnvironment })
    assert.equal(ping.status, 0, ping.stderr || ping.stdout)
    assert.equal(JSON.parse(ping.stdout)?.result?.reply, "pong")
    const status = await poll("the HGS primary application", () => {
      if (shell.exitCode !== null || shell.signalCode !== null) {
        throw new Error("HGS exited before becoming reachable")
      }
      const result = run([shellExecutable, "status"], { env: nestedEnvironment })
      if (result.status !== 0) return null
      const parsed = JSON.parse(result.stdout)
      return parsed?.ok && parsed?.result?.bars?.count > 0 ? parsed : null
    })

    assert.equal(status.result.running, true)
    assert.equal(status.result.fluidGlass.configured, false)
    assert.equal(status.result.fluidGlass.phase, "disabled")
    assert.ok(status.result.fluidGlass.desiredTargets > 0)
    assert.equal(status.result.fluidGlass.drawnTargets, 0)
    assert.equal(status.result.fluidGlass.fallbackRequired, true)
    assert.equal(status.result.configuration.validity, "defaults")
    assert.equal(status.result.bars.count, 1)
    assert.equal(status.result.bars.glass, 0)
    assert.equal(status.result.bars.neutral, 1)
    assert.equal(status.result.bars.clock.available, true)
    assert.match(status.result.bars.clock.text, / · /)
    assert.equal(status.result.bars.outputs.length, 1)
    assert.equal(status.result.bars.outputs[0].presentation, "neutral")
    assert.equal(status.result.bars.outputs[0].workspace.available, true)
    assert.equal(
      status.result.bars.outputs[0].namespace,
      "hgs:bar:WAYLAND-1",
    )

    const workspaceChange = nestedCommand(
      environment,
      instance,
      ["hyprctl", "dispatch", "workspace", "2"],
    )
    assert.equal(
      workspaceChange.status,
      0,
      workspaceChange.stderr || workspaceChange.stdout,
    )
    await poll("the bar workspace item to refresh", () => {
      const result = run([shellExecutable, "status"], {
        env: nestedEnvironment,
      })
      if (result.status !== 0) return null
      const current = JSON.parse(result.stdout)?.result
      return current?.bars?.outputs?.[0]?.workspace?.id === 2
        ? current
        : null
    })

    const layers = await poll("the HGS bar layer namespace", () => {
      const result = nestedCommand(environment, instance, ["hyprctl", "-j", "layers"])
      if (result.status !== 0) {
        throw new Error(result.stderr || result.stdout || "hyprctl layers failed")
      }
      const parsed = JSON.parse(result.stdout)
      const namespace = collectStrings(parsed).find((value) =>
        value.startsWith("hgs:bar:"),
      )
      if (!namespace) {
        throw new Error(`namespace absent from ${result.stdout.slice(0, 1_000)}`)
      }
      return { parsed, namespace }
    })
    assert.equal(layers.namespace, "hgs:bar:WAYLAND-1")

    const quit = run([shellExecutable, "quit"], { env: nestedEnvironment })
    assert.equal(quit.status, 0, quit.stderr || quit.stdout)
    const quitPayload = JSON.parse(quit.stdout)
    assert.equal(quitPayload?.result?.quitting, true)

    await poll(
      "HGS to release its application bus name",
      () => !applicationNameOwned(nestedEnvironment),
    )
    await poll("the owned HGS process group to exit", () =>
      !processGroupAlive(shell.pid),
    )
    await poll("bar layer teardown", () => {
      const result = nestedCommand(environment, instance, ["hyprctl", "-j", "layers"])
      if (result.status !== 0) {
        throw new Error(result.stderr || result.stdout || "hyprctl layers failed")
      }
      const values = collectStrings(JSON.parse(result.stdout))
      if (values.some((value) => value.startsWith("hgs:bar:"))) {
        throw new Error(`namespace remained in ${result.stdout.slice(0, 1_000)}`)
      }
      return true
    })

    verifiedNamespace = layers.namespace
  } catch (error) {
    printLogs(root)
    throw error
  } finally {
    shellStopped = await stopProcessGroup(shell)
    compositorStopped = await stopProcessGroup(compositor)
    closeSync(stdoutFd)
    closeSync(stderrFd)
    closeSync(hgsStdoutFd)
    closeSync(hgsStderrFd)
    rmSync(root, { recursive: true, force: true })
  }

  assert.equal(shellStopped, true, "owned HGS process group did not exit")
  assert.equal(compositorStopped, true, "nested Hyprland process group did not exit")
  assert.equal(existsSync(root), false, "temporary runtime tree was not removed")
  process.stdout.write(
    `PASS: nested Hyprland started HGS, exposed ${verifiedNamespace}, and shut it down cleanly\n`,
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
      env: { ...process.env, HGS_NESTED_DBUS: "1" },
      timeout: 45_000,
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

if (process.env.HGS_NESTED_DBUS !== "1") {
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
