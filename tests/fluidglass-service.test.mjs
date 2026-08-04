import assert from "node:assert/strict"
import test from "node:test"

import { DEFAULT_CONFIG } from "../src/config/defaults.ts"
import { DiagnosticService } from "../src/diagnostics/DiagnosticService.ts"
import { FluidGlassService } from "../src/services/fluidglass/FluidGlassService.ts"

const REQUIRED_OPERATIONS = [
  "capabilities",
  "status",
  "session.open",
  "session.replace",
  "session.heartbeat",
  "session.close",
]

function ok(value) {
  return { ok: true, value }
}

function failed(code, message = code, path = "") {
  return { ok: false, error: { code, path, message } }
}

function deferred() {
  let resolve
  const promise = new Promise((done) => {
    resolve = done
  })
  return { promise, resolve }
}

class ManualScheduler {
  constructor(clock) {
    this.clock = clock
    this.tasks = []
  }

  schedule(delayMs, callback) {
    const task = {
      at: this.clock.value + delayMs,
      callback,
      cancelled: false,
      cancel() {
        this.cancelled = true
      },
    }
    this.tasks.push(task)
    return task
  }

  async runNext() {
    const task = this.tasks
      .filter(({ cancelled }) => !cancelled)
      .sort((a, b) => a.at - b.at)[0]
    assert.ok(task, "expected a scheduled task")
    task.cancelled = true
    this.clock.value = task.at
    task.callback()
    await Promise.resolve()
    await Promise.resolve()
  }

  activeDelays() {
    return this.tasks
      .filter(({ cancelled }) => !cancelled)
      .map(({ at }) => at - this.clock.value)
      .sort((a, b) => a - b)
  }
}

class FakeClient {
  constructor() {
    this.calls = []
    this.sessionNumber = 0
    this.capabilityResult = ok({
      protocolVersions: [2],
      renderingReady: true,
      targetKinds: ["window", "layer", "region"],
      shapes: ["rounded-rect", "ring", "compound"],
      operations: REQUIRED_OPERATIONS,
      outputLiveness: true,
      targetLiveness: true,
      presentationHandoffs: null,
    })
    // No output draws until a test says so: the neutral-first default.
    this.livenessOutputs = []
    this.livenessTargets = []
    this.openResults = []
    this.replaceResults = []
    this.statusResults = []
    this.heartbeatResults = []
    this.closeResults = []
  }

  async capabilities(signal) {
    this.calls.push({ operation: "capabilities", signal })
    return this.capabilityResult
  }

  async runtimeStatus(signal) {
    this.calls.push({ operation: "status", signal })
    if (this.statusResults.length) return this.statusResults.shift()
    return ok({
      outputs: this.livenessOutputs,
      targets: this.livenessTargets,
      renderer: {
        state: "active",
        renderingReady: true,
        lastError: null,
      },
    })
  }

  async openSession(signal) {
    this.calls.push({ operation: "session.open", signal })
    if (this.openResults.length) return this.openResults.shift()
    this.sessionNumber += 1
    return ok({
      sessionId: `session-${this.sessionNumber}`,
      token: `token-${this.sessionNumber}`,
      generation: 0,
      leaseMs: 1000,
      expiresAtMs: 1000,
    })
  }

  async replaceSession(session, replacement, signal) {
    this.calls.push({ operation: "session.replace", session, replacement, signal })
    if (this.replaceResults.length) return this.replaceResults.shift()
    return ok({
      owner: `client:hyprshelld:${session.sessionId}`,
      generation: replacement.generation,
      expiresAtMs: session.expiresAtMs + 1000,
    })
  }

  async heartbeat(session, signal) {
    this.calls.push({ operation: "session.heartbeat", session, signal })
    if (this.heartbeatResults.length) return this.heartbeatResults.shift()
    return ok({
      sessionId: session.sessionId,
      generation: session.generation,
      leaseMs: session.leaseMs,
      expiresAtMs: session.expiresAtMs + session.leaseMs,
    })
  }

  async closeSession(session, signal) {
    this.calls.push({ operation: "session.close", session, signal })
    return this.closeResults.length
      ? this.closeResults.shift()
      : ok({ closed: true })
  }
}

class FakeEventMonitor {
  constructor() {
    this.listener = null
    this.connectionState = "stopped"
    this.startCalls = 0
    this.stopCalls = 0
  }

  subscribe(listener) {
    this.listener = listener
    listener({ kind: "connection", state: this.connectionState })
    return () => {
      if (this.listener === listener) this.listener = null
    }
  }

  start() {
    this.startCalls += 1
    this.connectionState = "connected"
    this.listener?.({ kind: "connection", state: "connected" })
  }

  stop() {
    this.stopCalls += 1
    this.connectionState = "stopped"
    this.listener?.({ kind: "connection", state: "stopped" })
  }

  emit(event) {
    this.listener?.(event)
  }
}

function target(
  id = "dash-dash1-DP-1",
  namespace = "hyprshelld:dash:dash1:DP-1",
) {
  return {
    id,
    kind: "layer",
    selector: { namespace },
    material: { source: "session", name: "bar" },
    shape: { kind: "rounded-rect", radius: 18 },
  }
}

function attachedTarget() {
  return {
    ...target(),
    shape: { kind: "rounded-rect", radius: 0 },
  }
}

function harness() {
  const clock = { value: 0, nowMs() { return this.value } }
  const scheduler = new ManualScheduler(clock)
  const client = new FakeClient()
  const events = new FakeEventMonitor()
  const records = []
  const service = new FluidGlassService(
    client,
    new DiagnosticService("debug", (record) => records.push(record)),
    scheduler,
    clock,
    events,
    { maximumAttempts: 3, baseDelayMs: 100, unavailableDelayMs: 5_000 },
  )
  const options = {
    enabled: true,
    material: DEFAULT_CONFIG.fluidGlass.material,
    compositorInstance: "nested-instance",
    eventSocketPath: "/tmp/nested/.socket2.sock",
  }
  return { clock, scheduler, client, events, records, service, options }
}

test("disabled configuration never contacts the plugin", async () => {
  const { service, client, options } = harness()
  await service.start({ ...options, enabled: false })
  assert.equal(service.status.phase, "disabled")
  assert.equal(client.calls.length, 0)
})

test("global enablement can open and close the transport without restarting", async () => {
  const { service, client, options } = harness()
  await service.start({ ...options, enabled: false })
  await service.setDesiredTargets([target()])
  assert.equal(client.calls.length, 0)

  await service.setEnabled(true)
  assert.equal(service.status.configured, true)
  assert.equal(service.status.transportActive, true)
  assert.equal(
    client.calls.some(({ operation }) => operation === "session.open"),
    true,
  )
  assert.equal(
    client.calls
      .filter(({ operation }) => operation === "session.replace")
      .at(-1).replacement.targets.length,
    1,
  )

  await service.setEnabled(false)
  assert.equal(service.status.configured, false)
  assert.equal(service.status.transportActive, false)
  assert.equal(service.status.phase, "disabled")
  assert.equal(service.status.desiredTargets, 0)
  assert.deepEqual(service.status.drawingOutputs, [])
  assert.equal(
    client.calls.some(({ operation }) => operation === "session.close"),
    true,
  )
})

test("global re-enable publishes only targets desired while disabled", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  await service.setEnabled(false)

  const replacementCount = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  ).length
  await service.setDesiredTargets([
    target("dash-dash1-DP-2", "hyprshelld:dash:dash1:DP-2"),
  ])
  await service.setEnabled(true)

  const replacements = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .slice(replacementCount)
  assert.equal(replacements.length, 1)
  assert.deepEqual(
    replacements[0].replacement.targets.map(({ id }) => id),
    ["dash-dash1-DP-2"],
  )
  assert.equal(client.sessionNumber, 2)
})

test("unchanged global enablement causes no transport churn", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  const calls = client.calls.length
  await service.setEnabled(true)
  assert.equal(client.calls.length, calls)
})

test("global disable rejects stale publication completion", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  const replacement = deferred()
  client.replaceResults.push(replacement.promise)
  const publishing = service.setDesiredTargets([target()])
  await Promise.resolve()

  await service.setEnabled(false)
  replacement.resolve(ok({
    owner: "client:hyprshelld:session-1",
    generation: 2,
    expiresAtMs: 3000,
  }))
  await publishing

  assert.equal(service.status.phase, "disabled")
  assert.equal(service.status.desiredTargets, 0)
  assert.deepEqual(service.status.drawingOutputs, [])
  assert.equal(service.status.activeGeneration, null)
})

test("rapid global toggles settle on a fresh enabled session", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])

  await service.setEnabled(false)
  await service.setDesiredTargets([target()])
  await service.setEnabled(true)

  assert.equal(service.status.configured, true)
  assert.equal(service.status.transportActive, true)
  assert.equal(service.status.desiredTargets, 1)
  assert.equal(client.sessionNumber, 2)
  assert.equal(
    client.calls
      .filter(({ operation }) => operation === "session.replace")
      .at(-1).replacement.targets.length,
    1,
  )
})

test("Fluid Glass subscribes without owning the shared event monitor", async () => {
  const { events, service, options } = harness()
  events.start()
  await service.start(options)
  await service.stop()
  assert.equal(events.startCalls, 1)
  assert.equal(events.stopCalls, 0)
  assert.equal(events.listener, null)
})

test("rejects unsupported capabilities without opening a session", async () => {
  const { service, client, options } = harness()
  client.capabilityResult = ok({
    protocolVersions: [1],
    renderingReady: true,
    targetKinds: ["layer"],
    shapes: ["rounded-rect"],
    operations: REQUIRED_OPERATIONS,
  })
  await service.start(options)
  assert.equal(service.status.phase, "plugin-incompatible")
  assert.equal(client.calls.some(({ operation }) => operation === "session.open"), false)
})

for (const [name, change] of [
  ["a required operation", {
    operations: REQUIRED_OPERATIONS.filter(
      (operation) => operation !== "session.heartbeat",
    ),
  }],
  ["layer targets", { targetKinds: ["window", "region"] }],
  ["rounded rectangles", { shapes: ["ring", "compound"] }],
  ["output liveness", { outputLiveness: false }],
]) {
  test(`rejects capabilities missing ${name}`, async () => {
    const { service, client, options } = harness()
    client.capabilityResult = ok({
      protocolVersions: [2],
      renderingReady: true,
      targetKinds: ["window", "layer", "region"],
      shapes: ["rounded-rect", "ring", "compound"],
      operations: REQUIRED_OPERATIONS,
      outputLiveness: true,
      ...change,
    })
    await service.start(options)
    assert.equal(service.status.phase, "plugin-incompatible")
    assert.equal(
      client.calls.some(({ operation }) => operation === "session.open"),
      false,
    )
  })
}

test("renderer readiness is separate from plugin compatibility", async () => {
  const { service, client, scheduler, options } = harness()
  client.capabilityResult = ok({
    protocolVersions: [2],
    renderingReady: false,
    targetKinds: ["layer"],
    shapes: ["rounded-rect", "compound"],
    operations: REQUIRED_OPERATIONS,
    outputLiveness: true,
  })
  await service.start(options)
  assert.equal(service.status.phase, "renderer-not-ready")
  assert.deepEqual(service.status.drawingOutputs, [])
  assert.deepEqual(scheduler.activeDelays(), [100])
})

test("opens one session and publishes complete monotonic generations", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  await service.setDesiredTargets([
    target(),
    target("dash-dash1-HDMI-A-1", "hyprshelld:dash:dash1:HDMI-A-1"),
  ])
  await service.setDesiredTargets([
    target("dash-dash1-HDMI-A-1", "hyprshelld:dash:dash1:HDMI-A-1"),
  ])

  const replacements = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  )
  assert.deepEqual(
    replacements.map(({ replacement }) => replacement.generation),
    [1, 2, 3, 4],
  )
  assert.deepEqual(
    replacements.map(({ replacement }) => replacement.targets.length),
    [0, 1, 2, 1],
  )
  assert.equal(service.status.activeGeneration, 4)
})

test("shape replacement republishes the same target in a fresh generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  await service.setDesiredTargets([{
    ...target(),
    shape: { kind: "rounded-rect", radius: 0 },
  }])

  const replacements = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  )
  assert.deepEqual(
    replacements.map(({ replacement }) => replacement.generation),
    [1, 2, 3],
  )
  assert.deepEqual(replacements.at(-1).replacement.targets[0], {
    ...target(),
    shape: { kind: "rounded-rect", radius: 0 },
  })
  assert.deepEqual(service.status.drawingOutputs, [])
})

test("published targets stay neutral until an output reports drawing", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.equal(service.status.phase, "session-active")
  assert.equal(service.status.lastSynchronization, "liveness-confirmed")
  assert.deepEqual(service.status.drawingOutputs, [])

  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: true }]
  await service.refreshLiveness()
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])
})

test("event notifications never open the gate without an observed row", async () => {
  const { service, client, events, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  events.emit({
    kind: "fluid-glass",
    source: "hyprfluidglass",
    signal: "readiness",
  })
  await new Promise((resolve) => setImmediate(resolve))
  assert.deepEqual(service.status.drawingOutputs, [])

  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: true }]
  events.emit({
    kind: "fluid-glass",
    source: "hyprfluidglass",
    signal: "readiness",
  })
  await new Promise((resolve) => setImmediate(resolve))
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])
})

test("event disconnect fails the gate closed until liveness is re-observed", async () => {
  const { service, client, events, options } = harness()
  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: true }]
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])

  events.emit({ kind: "connection", state: "disconnected" })
  assert.deepEqual(service.status.drawingOutputs, [])
  assert.equal(service.status.phase, "degraded")

  events.emit({ kind: "connection", state: "connected" })
  await new Promise((resolve) => setImmediate(resolve))
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])
  assert.equal(service.status.phase, "session-active")
  assert.equal(service.status.lastError, null)
})

test("rapid desired-state changes coalesce behind an in-flight generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  const first = deferred()
  client.replaceResults.push(first.promise)
  const updateA = service.setDesiredTargets([
    target("dash-dash1-a", "hyprshelld:dash:dash1:a"),
  ])
  const updateB = service.setDesiredTargets([
    target("dash-dash1-b", "hyprshelld:dash:dash1:b"),
  ])
  first.resolve(ok({
    owner: "client:hyprshelld:session-1",
    generation: 2,
    expiresAtMs: 3000,
  }))
  await Promise.all([updateA, updateB])
  const replacements = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  )
  assert.deepEqual(
    replacements.map(({ replacement }) => [
      replacement.generation,
      replacement.targets.map(({ id }) => id),
    ]),
    [
      [1, []],
      [2, ["dash-dash1-a"]],
      [3, ["dash-dash1-b"]],
    ],
  )
})

test("heartbeat renewal preserves generation and reschedules before expiry", async () => {
  const { service, client, scheduler, options } = harness()
  await service.start(options)
  assert.ok(scheduler.activeDelays().includes(500))
  await service.heartbeatNow()
  const heartbeat = client.calls.find(
    ({ operation }) => operation === "session.heartbeat",
  )
  assert.equal(heartbeat.session.generation, 1)
  assert.equal(service.status.phase, "session-active")
})

test("heartbeat response for another session is rejected", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.heartbeatResults.push(ok({
    sessionId: "another-session",
    generation: 1,
    leaseMs: 1000,
    expiresAtMs: 2000,
  }))
  await service.heartbeatNow()
  assert.equal(service.status.phase, "degraded")
  assert.equal(service.status.activeGeneration, null)
  assert.equal(service.status.lastError.code, "stale-generation")
})

test("heartbeat failure immediately fails the gate closed and reconnects", async () => {
  const { service, client, scheduler, options } = harness()
  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: true }]
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])
  client.heartbeatResults.push(failed("transport-failed", "heartbeat timed out"))
  await service.heartbeatNow()
  assert.equal(service.status.phase, "degraded")
  assert.deepEqual(service.status.drawingOutputs, [])
  assert.ok(scheduler.activeDelays().includes(100))
})

test("lease expiry fails closed", async () => {
  const { service, scheduler, clock, options } = harness()
  await service.start(options)
  const delays = scheduler.activeDelays()
  assert.ok(delays.includes(500))
  assert.ok(delays.includes(2000))
  const leaseTask = scheduler.tasks.find(
    ({ at, cancelled }) => at === 2000 && !cancelled,
  )
  assert.ok(leaseTask)
  clock.value = 2000
  leaseTask.callback()
  assert.equal(service.status.phase, "degraded")
  assert.equal(service.status.activeGeneration, null)
})

test("plugin reload creates a fresh session and republishes desired state", async () => {
  const { service, client, scheduler, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  service.notifyPluginReload()
  assert.equal(service.status.phase, "reconnecting")
  assert.deepEqual(service.status.drawingOutputs, [])
  await scheduler.runNext()
  await Promise.resolve()
  await Promise.resolve()
  assert.equal(
    client.calls.filter(({ operation }) => operation === "session.open").length,
    2,
  )
  const replacements = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  )
  assert.equal(replacements.at(-1).session.sessionId, "session-2")
  assert.equal(replacements.at(-1).replacement.generation, 1)
  assert.deepEqual(
    replacements.at(-1).replacement.targets.map(({ id }) => id),
    ["dash-dash1-DP-1"],
  )
})

test("plugin reload during a liveness poll ignores the stale result", async () => {
  const { service, client, scheduler, options } = harness()
  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: true }]
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])

  const stale = deferred()
  client.statusResults.push(stale.promise)
  const refreshing = service.refreshLiveness()
  await Promise.resolve()

  service.notifyPluginReload()
  assert.deepEqual(service.status.drawingOutputs, [])

  stale.resolve(ok({
    outputs: [{ name: "DP-1", generation: 1, drawing: true }],
    renderer: { state: "active", renderingReady: true, lastError: null },
  }))
  await refreshing
  assert.deepEqual(
    service.status.drawingOutputs,
    [],
    "a liveness answer from before the reload must not reopen the gate",
  )
  await scheduler.runNext()
  await Promise.resolve()
  await Promise.resolve()
  assert.equal(service.status.activeGeneration, 1)
})

test("bounded fast retries enter plugin-unavailable with a low-frequency probe", async () => {
  const { service, client, scheduler, options } = harness()
  client.capabilityResult = failed("transport-failed", "missing")
  await service.start(options)
  assert.equal(service.status.phase, "degraded")
  await scheduler.runNext()
  await scheduler.runNext()
  await scheduler.runNext()
  await Promise.resolve()
  assert.equal(service.status.phase, "plugin-unavailable")
  assert.deepEqual(scheduler.activeDelays(), [5_000])
})

test("a plugin restored after the unavailable state opens a fresh session", async () => {
  const { service, client, scheduler, options } = harness()
  client.capabilityResult = failed("transport-failed", "missing")
  await service.start(options)
  await service.setDesiredTargets([target()])
  await scheduler.runNext()
  await scheduler.runNext()
  await scheduler.runNext()
  assert.equal(service.status.phase, "plugin-unavailable")
  assert.deepEqual(scheduler.activeDelays(), [5_000])

  client.capabilityResult = ok({
    protocolVersions: [2],
    renderingReady: true,
    targetKinds: ["window", "layer", "region"],
    shapes: ["rounded-rect", "ring", "compound"],
    operations: REQUIRED_OPERATIONS,
    outputLiveness: true,
  })
  await scheduler.runNext()
  await Promise.resolve()
  await Promise.resolve()

  assert.equal(service.status.pluginAvailable, true)
  assert.equal(service.status.activeGeneration, 1)
  assert.equal(
    client.calls.filter(({ operation }) => operation === "session.open").length,
    1,
  )
  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1)
  assert.deepEqual(
    replacement.replacement.targets.map(({ id }) => id),
    ["dash-dash1-DP-1"],
  )
})

test("an observed not-drawing row immediately restores fallback", async () => {
  const { service, client, events, options } = harness()
  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: true }]
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])

  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: false }]
  events.emit({
    kind: "fluid-glass",
    source: "hgsglass",
    signal: "readiness",
  })
  await new Promise((resolve) => setImmediate(resolve))
  assert.deepEqual(service.status.drawingOutputs, [])
})

test("heartbeat renewal cannot invalidate an in-flight generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  const replacement = deferred()
  client.replaceResults.push(replacement.promise)
  const update = service.setDesiredTargets([target()])
  await Promise.resolve()
  await service.heartbeatNow()
  replacement.resolve(ok({
    owner: "client:hyprshelld:session-1",
    generation: 2,
    expiresAtMs: 3000,
  }))
  await update
  assert.equal(service.status.activeGeneration, 2)
})

test("unchanged targets do not publish another generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  const before = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  ).length
  await service.setDesiredTargets([target()])
  const after = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  ).length
  assert.equal(after, before)
})

test("a material change republishes the complete current generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])

  await service.setMaterial({
    ...DEFAULT_CONFIG.fluidGlass.material,
    glassLevel: 0.8,
    blurLevel: 0.6,
  })

  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.equal(replacement.generation, 3)
  assert.equal(replacement.targets.length, 1)
  assert.equal(replacement.materials.bar.glass_level, 0.8)
  assert.equal(replacement.materials.bar.blur_level, 0.6)
  assert.equal(replacement.materials.bar.tint_enabled, true)
  assert.equal(replacement.materials.bar.tint_color, "#323232")
})

test("an unchanged material does not publish another generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  const before = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  ).length

  await service.setMaterial({ ...DEFAULT_CONFIG.fluidGlass.material })

  const after = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  ).length
  assert.equal(after, before)
})

test("a material change during publication queues a fresh generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  const pending = deferred()
  client.replaceResults.push(pending.promise)
  const targetUpdate = service.setDesiredTargets([target()])
  await Promise.resolve()
  const materialUpdate = service.setMaterial({
    ...DEFAULT_CONFIG.fluidGlass.material,
    glassLevel: 0.8,
  })

  pending.resolve(ok({
    owner: "client:hyprshelld:session-1",
    generation: 2,
    expiresAtMs: 3000,
  }))
  await Promise.all([targetUpdate, materialUpdate])

  const replacements = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .slice(-2)
  assert.deepEqual(
    replacements.map(({ replacement }) => replacement.generation),
    [2, 3],
  )
  assert.equal(replacements[0].replacement.materials.bar.glass_level, 0.5)
  assert.equal(replacements[1].replacement.materials.bar.glass_level, 0.8)
})

test("removing and recreating the same target publishes fresh generations", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])

  await service.setDesiredTargets([])
  await service.setDesiredTargets([target()])

  assert.equal(service.status.activeGeneration, 4)
  assert.deepEqual(
    client.calls
      .filter(({ operation }) => operation === "session.replace")
      .slice(-2)
      .map(({ replacement }) => replacement.targets.length),
    [0, 1],
  )
})

test("duplicate layer namespaces are rejected before publication", async () => {
  const { service, options } = harness()
  await service.start(options)
  await assert.rejects(
    service.setDesiredTargets([
      target("one", "hyprshelld:dash:dash1:DP-1"),
      target("two", "hyprshelld:dash:dash1:DP-1"),
    ]),
    /Duplicate Fluid Glass layer namespace/,
  )
})

test("orderly shutdown closes an active session and fails the gate closed", async () => {
  const { service, client, options } = harness()
  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: true }]
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])
  await service.stop()
  assert.equal(service.status.phase, "closed")
  assert.deepEqual(service.status.drawingOutputs, [])
  assert.equal(
    client.calls.filter(({ operation }) => operation === "session.close").length,
    1,
  )
})

test("shutdown during session open prevents stale completion", async () => {
  const { service, client, options } = harness()
  const opening = deferred()
  client.openResults.push(opening.promise)
  const starting = service.start(options)
  await Promise.resolve()
  const stopping = service.stop()
  opening.resolve(ok({
    sessionId: "stale",
    token: "secret",
    generation: 0,
    leaseMs: 1000,
    expiresAtMs: 1000,
  }))
  await Promise.all([starting, stopping])
  assert.equal(service.status.phase, "closed")
  assert.equal(service.status.activeGeneration, null)
})

test("shutdown during a liveness poll prevents stale gate authorization", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])

  const stale = deferred()
  client.statusResults.push(stale.promise)
  const refreshing = service.refreshLiveness()
  await Promise.resolve()
  await service.stop()
  stale.resolve(ok({
    outputs: [{ name: "DP-1", generation: 1, drawing: true }],
    renderer: { state: "active", renderingReady: true, lastError: null },
  }))
  await refreshing
  assert.equal(service.status.phase, "closed")
  assert.deepEqual(service.status.drawingOutputs, [])
})

test("ownership tokens never enter diagnostic records", async () => {
  const { service, records, options } = harness()
  await service.start(options)
  await service.stop()
  const serialized = JSON.stringify(records)
  assert.equal(serialized.includes("token-1"), false)
})

test("a republish never clears the output liveness gate", async () => {
  const { service, client, options } = harness()
  client.livenessOutputs = [
    { name: "DP-1", generation: 3, drawing: true },
  ]
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])

  // The gate is level-triggered: publishing a new generation must not touch
  // it. Only an observed row, or loss of the session, may.
  await service.setDesiredTargets([attachedTarget()])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])

  client.livenessOutputs = [
    { name: "DP-1", generation: 3, drawing: false },
  ]
  await service.refreshLiveness()
  assert.deepEqual(service.status.drawingOutputs, [])

  client.livenessOutputs = [
    { name: "DP-1", generation: 3, drawing: true },
  ]
  await service.refreshLiveness()
  service.notifyPluginReload()
  assert.deepEqual(
    service.status.drawingOutputs,
    [],
    "plugin loss must fail the gate closed",
  )
})

test("one output's lost row cannot revoke another output's glass", async () => {
  const { service, client, options } = harness()
  client.livenessOutputs = [
    { name: "DP-1", generation: 1, drawing: true },
    { name: "DP-2", generation: 1, drawing: true },
  ]
  await service.start(options)
  await service.setDesiredTargets([
    target(),
    target("dash-dash1-DP-2", "hyprshelld:dash:dash1:DP-2"),
  ])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1", "DP-2"])

  client.livenessOutputs = [
    { name: "DP-1", generation: 1, drawing: false },
    { name: "DP-2", generation: 1, drawing: true },
  ]
  await service.refreshLiveness()
  assert.deepEqual(service.status.drawingOutputs, ["DP-2"])
})

test("exact liveness keeps same-output targets independent", async () => {
  const { service, client, options } = harness()
  client.livenessOutputs = [{ name: "DP-1", generation: 4, drawing: true }]
  await service.start(options)
  await service.setDesiredTargets([
    target("dash1", "hyprshelld:dash:dash1:DP-1"),
    target("dash2", "hyprshelld:dash:dash2:DP-1"),
  ])
  client.livenessTargets = [{
    owner: "client:hyprshelld:session-1",
    sessionGeneration: service.status.activeGeneration,
    targetId: "dash1",
    state: "accepted",
    presentations: [{
      output: "DP-1",
      outputGeneration: 4,
      state: "drawn",
      drawing: true,
    }],
  }, {
    owner: "client:hyprshelld:session-1",
    sessionGeneration: service.status.activeGeneration,
    targetId: "dash2",
    state: "accepted",
    presentations: [{
      output: "DP-1",
      outputGeneration: 4,
      state: "attached",
      drawing: false,
    }],
  }]
  await service.refreshLiveness()

  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])
  assert.deepEqual(service.status.drawingTargets, ["dash1"])
  assert.equal(service.status.targetLiveness, true)
})

test("stale target liveness cannot cross a session generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target("dash1", "hyprshelld:dash:dash1:DP-1")])
  client.livenessTargets = [{
    owner: "client:hyprshelld:session-1",
    sessionGeneration: service.status.activeGeneration - 1,
    targetId: "dash1",
    state: "accepted",
    presentations: [{
      output: "DP-1",
      outputGeneration: 3,
      state: "drawn",
      drawing: true,
    }],
  }]
  await service.refreshLiveness()
  assert.deepEqual(service.status.drawingTargets, [])
})

test("a vanished liveness row fails that output closed", async () => {
  const { service, client, options } = harness()
  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: true }]
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])

  // A row the plugin stops reporting is a loss of certainty, and the gate
  // fails closed on loss of certainty.
  client.livenessOutputs = []
  await service.refreshLiveness()
  assert.deepEqual(service.status.drawingOutputs, [])
})

test("a renderer failure during a liveness poll fails the session closed", async () => {
  const { service, client, options } = harness()
  client.livenessOutputs = [{ name: "DP-1", generation: 1, drawing: true }]
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.deepEqual(service.status.drawingOutputs, ["DP-1"])

  client.statusResults.push(ok({
    outputs: [{ name: "DP-1", generation: 1, drawing: true }],
    renderer: {
      state: "failed",
      renderingReady: false,
      lastError: {
        code: "shader-failed",
        path: "renderer",
        message: "shader setup failed",
      },
    },
  }))
  await service.refreshLiveness()
  assert.equal(service.status.phase, "degraded")
  assert.deepEqual(service.status.drawingOutputs, [])
  assert.equal(service.status.lastError.code, "shader-failed")
})
