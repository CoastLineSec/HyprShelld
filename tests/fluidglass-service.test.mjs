import assert from "node:assert/strict"
import test from "node:test"

import { DiagnosticService } from "../src/diagnostics/DiagnosticService.ts"
import { FluidGlassService } from "../src/services/fluidglass/FluidGlassService.ts"

const REQUIRED_OPERATIONS = [
  "capabilities",
  "status",
  "session.open",
  "session.replace",
  "session.heartbeat",
  "session.close",
  "target.inspect",
]

function ok(value) {
  return { ok: true, value }
}

function failed(code, message = code) {
  return { ok: false, error: { code, path: "", message } }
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
    })
    this.openResults = []
    this.replaceResults = []
    this.inspectResults = []
    this.heartbeatResults = []
    this.closeResults = []
  }

  async capabilities(signal) {
    this.calls.push({ operation: "capabilities", signal })
    return this.capabilityResult
  }

  async runtimeStatus(signal) {
    this.calls.push({ operation: "status", signal })
    return ok({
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
      owner: `client:hyprglassshell:${session.sessionId}`,
      generation: replacement.generation,
      expiresAtMs: session.expiresAtMs + 1000,
    })
  }

  async inspectTarget(session, targetId, signal) {
    this.calls.push({ operation: "target.inspect", session, targetId, signal })
    if (this.inspectResults.length) return this.inspectResults.shift()
    return ok({
      owner: `client:hyprglassshell:${session.sessionId}`,
      generation: session.generation,
      targetId,
      state: "accepted",
      presentationStates: ["attached"],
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

function target(id = "foundation-DP-1", namespace = "hgs:foundation:DP-1") {
  return {
    id,
    kind: "layer",
    selector: { namespace },
    material: { source: "session", name: "foundation" },
    shape: { kind: "rounded-rect", radius: 18 },
  }
}

function harness() {
  const clock = { value: 0, nowMs() { return this.value } }
  const scheduler = new ManualScheduler(clock)
  const client = new FakeClient()
  const records = []
  const service = new FluidGlassService(
    client,
    new DiagnosticService("debug", (record) => records.push(record)),
    scheduler,
    clock,
    { maximumAttempts: 3, baseDelayMs: 100 },
  )
  const options = {
    enabled: true,
    activateProtocol: true,
    material: { glassLevel: 0.5, tintEnabled: true, tintColor: "#DCEBFF" },
  }
  return { clock, scheduler, client, records, service, options }
}

test("disabled configuration never contacts the plugin", async () => {
  const { service, client, options } = harness()
  await service.start({ ...options, enabled: false })
  assert.equal(service.status.phase, "disabled")
  assert.equal(client.calls.length, 0)
})

test("application integration can remain intentionally inert", async () => {
  const { service, client, options } = harness()
  await service.start({ ...options, activateProtocol: false })
  await service.setDesiredTargets([target()])
  assert.equal(service.status.phase, "renderer-not-ready")
  assert.equal(service.status.fallbackRequired, true)
  assert.equal(client.calls.length, 0)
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

test("renderer readiness is separate from plugin compatibility", async () => {
  const { service, client, scheduler, options } = harness()
  client.capabilityResult = ok({
    protocolVersions: [2],
    renderingReady: false,
    targetKinds: ["layer"],
    shapes: ["rounded-rect"],
    operations: REQUIRED_OPERATIONS,
  })
  await service.start(options)
  assert.equal(service.status.phase, "renderer-not-ready")
  assert.equal(service.status.fallbackRequired, false)
  assert.deepEqual(scheduler.activeDelays(), [100])
})

test("opens one session and publishes complete monotonic generations", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  await service.setDesiredTargets([
    target(),
    target("foundation-HDMI-A-1", "hgs:foundation:HDMI-A-1"),
  ])
  await service.setDesiredTargets([
    target("foundation-HDMI-A-1", "hgs:foundation:HDMI-A-1"),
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

test("attached targets remain on fallback until positively drawn", async () => {
  const { service, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  assert.equal(service.status.phase, "awaiting-draw-acknowledgement")
  assert.equal(service.status.drawnTargets, 0)
  assert.equal(service.status.fallbackRequired, true)
})

test("a current inspect acknowledgement authorizes only its target", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(ok({
    owner: "client:hyprglassshell:session-1",
    generation: 2,
    targetId: "foundation-DP-1",
    state: "accepted",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.phase, "target-drawn")
  assert.equal(service.isTargetDrawn("foundation-DP-1"), true)
  assert.equal(service.status.fallbackRequired, false)
})

test("stale readiness events cannot authorize a newer generation", async () => {
  const { service, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  service.observeReadiness({
    owner: "client:hyprglassshell:session-1",
    generation: 1,
    targetId: "foundation-DP-1",
    state: "drawn",
  })
  assert.equal(service.status.drawnTargets, 0)
  service.observeReadiness({
    owner: "client:hyprglassshell:session-1",
    generation: 2,
    targetId: "foundation-DP-1",
    state: "drawn",
  })
  assert.equal(service.status.drawnTargets, 1)
})

test("rapid desired-state changes coalesce behind an in-flight generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  const first = deferred()
  client.replaceResults.push(first.promise)
  const updateA = service.setDesiredTargets([target("a", "hgs:foundation:a")])
  const updateB = service.setDesiredTargets([target("b", "hgs:foundation:b")])
  first.resolve(ok({
    owner: "client:hyprglassshell:session-1",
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
      [2, ["a"]],
      [3, ["b"]],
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

test("heartbeat failure immediately revokes drawn readiness and reconnects", async () => {
  const { service, client, scheduler, options } = harness()
  await service.start(options)
  client.inspectResults.push(ok({
    owner: "client:hyprglassshell:session-1",
    generation: 2,
    targetId: "foundation-DP-1",
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.drawnTargets, 1)
  client.heartbeatResults.push(failed("transport-failed", "heartbeat timed out"))
  await service.heartbeatNow()
  assert.equal(service.status.phase, "degraded")
  assert.equal(service.status.drawnTargets, 0)
  assert.equal(service.status.fallbackRequired, true)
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
  assert.equal(service.status.drawnTargets, 0)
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
    ["foundation-DP-1"],
  )
})

test("bounded retries end in plugin-unavailable", async () => {
  const { service, client, scheduler, options } = harness()
  client.capabilityResult = failed("transport-failed", "missing")
  await service.start(options)
  assert.equal(service.status.phase, "degraded")
  await scheduler.runNext()
  await scheduler.runNext()
  await scheduler.runNext()
  await Promise.resolve()
  assert.equal(service.status.phase, "plugin-unavailable")
})

test("current non-drawn readiness immediately restores fallback", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(ok({
    owner: "client:hyprglassshell:session-1",
    generation: 2,
    targetId: "foundation-DP-1",
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.fallbackRequired, false)
  service.observeReadiness({
    owner: "client:hyprglassshell:session-1",
    generation: 2,
    targetId: "foundation-DP-1",
    state: "detached",
    presentation: {
      output: "DP-1",
      outputGeneration: 1,
      stage: "post-layer",
    },
  })
  assert.equal(service.status.drawnTargets, 0)
  assert.equal(service.status.fallbackRequired, true)
  assert.equal(service.status.phase, "awaiting-draw-acknowledgement")
})

test("unresolved targets remain in the resolution phase", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(ok({
    owner: "client:hyprglassshell:session-1",
    generation: 2,
    targetId: "foundation-DP-1",
    state: "unresolved",
    presentationStates: [],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.phase, "awaiting-target-resolution")
  assert.equal(service.status.fallbackRequired, true)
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
    owner: "client:hyprglassshell:session-1",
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

test("removing and recreating the same target revokes stale draw readiness", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(ok({
    owner: "client:hyprglassshell:session-1",
    generation: 2,
    targetId: "foundation-DP-1",
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.isTargetDrawn("foundation-DP-1"), true)

  await service.setDesiredTargets([])
  await service.setDesiredTargets([target()])

  assert.equal(service.isTargetDrawn("foundation-DP-1"), false)
  assert.equal(service.status.fallbackRequired, true)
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
      target("one", "hgs:foundation:DP-1"),
      target("two", "hgs:foundation:DP-1"),
    ]),
    /Duplicate Fluid Glass layer namespace/,
  )
})

test("orderly shutdown closes an active session and clears readiness", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  await service.stop()
  assert.equal(service.status.phase, "closed")
  assert.equal(service.status.drawnTargets, 0)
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

test("ownership tokens never enter diagnostic records", async () => {
  const { service, records, options } = harness()
  await service.start(options)
  await service.stop()
  const serialized = JSON.stringify(records)
  assert.equal(serialized.includes("token-1"), false)
})
