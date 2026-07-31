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
  "target.inspect",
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
      presentationHandoffs: null,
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
      handoffs: (replacement.handoffs ?? []).map((handoff) => ({
        targetId: handoff.target_id,
        sourceGeneration: handoff.source_generation,
        successorGeneration: replacement.generation,
        expiresAtMs: 750,
        state: "retained",
        morph: handoff.morph
          ? {
              transitionId: handoff.morph.transition_id,
              state: "active",
              coordinateSpace:
                handoff.morph.coordinate_space ?? "surface-local",
              anchorMs: 1000,
              durationMs: handoff.morph.duration_ms,
              easing: "ease-out-cubic",
              source: {
                rect: handoff.morph.source?.rect ??
                  { x: 12, y: 8, width: 1256, height: 44 },
                radius: handoff.morph.source?.radius ?? 18,
              },
              destination: {
                rect: handoff.morph.destination?.rect ?? {
                    x: replacement.targets[0].geometry.x,
                    y: replacement.targets[0].geometry.y,
                    width: replacement.targets[0].geometry.width,
                    height: replacement.targets[0].geometry.height,
                  },
                radius: handoff.morph.destination?.radius ??
                  replacement.targets[0].shape.radius,
              },
            }
          : null,
        presentations: [{
          output: "DP-1",
          outputGeneration: 1,
          stage: "post-layer",
          state: "retained",
        }],
      })),
      visibilityTransitions:
        (replacement.visibility_transitions ?? []).map((transition) => {
          const hidden = transition.edge === "top"
            ? { x: 0, y: -transition.travel }
            : transition.edge === "bottom"
              ? { x: 0, y: transition.travel }
              : transition.edge === "left"
                ? { x: -transition.travel, y: 0 }
                : { x: transition.travel, y: 0 }
          return {
            targetId: transition.target_id,
            transitionId: transition.transition_id,
            sourceGeneration: transition.source_generation,
            successorGeneration: replacement.generation,
            direction: transition.direction,
            state: "active",
            anchorMs: 1_000,
            durationMs: transition.duration_ms,
            easing: "ease-out-cubic",
            activation: "first-successful-draw",
            startingProgress: 0,
            sourceOffset: transition.direction === "hide"
              ? { x: 0, y: 0 }
              : hidden,
            destinationOffset: transition.direction === "hide"
              ? hidden
              : { x: 0, y: 0 },
            sourceOpacity: transition.direction === "hide" ? 1 : 0,
            destinationOpacity: transition.direction === "hide" ? 0 : 1,
            output: transition.output,
            outputGeneration: 1,
            detail: "active",
          }
        }),
    })
  }

  async inspectTarget(session, targetId, signal) {
    this.calls.push({ operation: "target.inspect", session, targetId, signal })
    if (this.inspectResults.length) return this.inspectResults.shift()
    return ok({
      owner: `client:hyprglassshell:${session.sessionId}`,
      generation: session.generation,
      targetId,
      namespace: targetId.replace("bar-", "hgs:bar:"),
      state: "accepted",
      handoff: null,
      presentations: [{
        output: "DP-1",
        outputGeneration: 1,
        stage: "post-layer",
        state: "attached",
        sequence: 1,
      }],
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

function target(id = "bar-DP-1", namespace = "hgs:bar:DP-1") {
  return {
    id,
    kind: "layer",
    selector: { namespace },
    material: { source: "session", name: "bar" },
    shape: { kind: "rounded-rect", radius: 18 },
    geometry: {
      space: "surface-local",
      x: 12,
      y: 8,
      width: 1256,
      height: 44,
    },
  }
}

function attachedTarget() {
  return {
    ...target(),
    shape: { kind: "rounded-rect", radius: 0 },
    geometry: {
      space: "surface-local",
      x: 0,
      y: 0,
      width: 1280,
      height: 44,
    },
  }
}

function enablePresentationHandoffs(client) {
  client.capabilityResult = ok({
    ...client.capabilityResult.value,
    presentationHandoffs: {
      retainUntilDrawn: true,
      targetKinds: ["layer"],
      maximumTimeoutMs: 2000,
      geometryMorph: null,
    },
  })
}

function enablePresentationMorphs(client) {
  enablePresentationHandoffs(client)
  client.capabilityResult.value.presentationHandoffs.geometryMorph = {
    layerTargets: true,
    coordinateSpace: "surface-local",
    coordinateSpaces: ["surface-local"],
    shapes: ["rounded-rect-uniform-radius"],
    easings: ["ease-out-cubic"],
    anchor: "compositor-monotonic",
    reversal: true,
    maximumDurationMs: 1000,
  }
}

function enableOutputLocalPresentationMorphs(client) {
  enablePresentationMorphs(client)
  client.capabilityResult.value.presentationHandoffs.geometryMorph
    .coordinateSpaces = ["surface-local", "output-local"]
}

function enableVisibilityTransitions(client) {
  client.capabilityResult = ok({
    ...client.capabilityResult.value,
    visibilityTransitions: {
      layerTargets: true,
      translation: true,
      opacity: true,
      activation: "first-successful-draw",
      anchor: "compositor-monotonic",
      easings: ["ease-out-cubic"],
      reversal: true,
      supersession: true,
      maximumDurationMs: 1000,
    },
  })
}

function inspection({
  owner = "client:hyprglassshell:session-1",
  generation = 2,
  targetId = "bar-DP-1",
  namespace = "hgs:bar:DP-1",
  state = "accepted",
  detail = null,
  presentationStates = ["attached"],
  handoff = null,
  visibilityTransition = null,
} = {}) {
  return ok({
    owner,
    generation,
    targetId,
    namespace,
    state,
    detail,
    handoff,
    visibilityTransition,
    presentations: presentationStates.map((presentationState, index) => ({
      output: "DP-1",
      outputGeneration: 1,
      stage: "post-layer",
      state: presentationState,
      sequence: index + 1,
    })),
  })
}

function retainedHandoff(
  targetId,
  output,
  sourceGeneration = 2,
  successorGeneration = 3,
) {
  return {
    targetId,
    sourceGeneration,
    successorGeneration,
    expiresAtMs: 750,
    state: "retained",
    presentations: [{
      output,
      outputGeneration: 1,
      stage: "post-layer",
      state: "retained",
    }],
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
  assert.equal(service.status.drawnTargets, 0)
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
    target("bar-DP-2", "hgs:bar:DP-2"),
  ])
  await service.setEnabled(true)

  const replacements = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .slice(replacementCount)
  assert.equal(replacements.length, 1)
  assert.deepEqual(
    replacements[0].replacement.targets.map(({ id }) => id),
    ["bar-DP-2"],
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
    owner: "client:hyprglassshell:session-1",
    generation: 2,
    expiresAtMs: 3000,
  }))
  await publishing

  assert.equal(service.status.phase, "disabled")
  assert.equal(service.status.desiredTargets, 0)
  assert.equal(service.status.drawnTargets, 0)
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
      (operation) => operation !== "target.inspect",
    ),
  }],
  ["layer targets", { targetKinds: ["window", "region"] }],
  ["rounded rectangles", { shapes: ["ring", "compound"] }],
]) {
  test(`rejects capabilities missing ${name}`, async () => {
    const { service, client, options } = harness()
    client.capabilityResult = ok({
      protocolVersions: [2],
      renderingReady: true,
      targetKinds: ["window", "layer", "region"],
      shapes: ["rounded-rect", "ring", "compound"],
      operations: REQUIRED_OPERATIONS,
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
    target("bar-HDMI-A-1", "hgs:bar:HDMI-A-1"),
  ])
  await service.setDesiredTargets([
    target("bar-HDMI-A-1", "hgs:bar:HDMI-A-1"),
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
    geometry: {
      space: "surface-local",
      x: 0,
      y: 0,
      width: 1280,
      height: 44,
    },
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
    geometry: {
      space: "surface-local",
      x: 0,
      y: 0,
      width: 1280,
      height: 44,
    },
  })
  assert.equal(service.status.drawnTargets, 0)
  assert.equal(service.status.fallbackRequired, true)
})

test("accepted attachment handoff remains presented until successor draw", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.isTargetDrawn("bar-DP-1"), true)

  client.inspectResults.push(inspection({
    generation: 3,
    presentationStates: ["attached"],
    handoff: {
      targetId: "bar-DP-1",
      sourceGeneration: 2,
      successorGeneration: 3,
      expiresAtMs: 750,
      state: "retained",
      presentations: [{
        output: "DP-1",
        outputGeneration: 1,
        stage: "post-layer",
        state: "retained",
      }],
    },
  }))
  const publication = await service.setDesiredTargets(
    [attachedTarget()],
    { handoffTargetIds: ["bar-DP-1"] },
  )

  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.deepEqual(replacement.handoffs, [{
    target_id: "bar-DP-1",
    source_generation: 2,
    mode: "retain-until-drawn",
    timeout_ms: 750,
  }])
  assert.equal(service.isTargetDrawn("bar-DP-1"), false)
  assert.equal(service.isTargetPresented("bar-DP-1"), true)
  assert.equal(service.status.retainedTargets, 1)
  assert.equal(service.status.neutralTargets, 0)
  assert.deepEqual(publication.acceptedHandoffTargetIds, ["bar-DP-1"])

  client.inspectResults.push(inspection({
    generation: 3,
    presentationStates: ["drawn"],
    handoff: {
      targetId: "bar-DP-1",
      sourceGeneration: 2,
      successorGeneration: 3,
      expiresAtMs: 750,
      state: "completed",
      presentations: [{
        output: "DP-1",
        outputGeneration: 1,
        stage: "post-layer",
        state: "completed",
      }],
    },
  }))
  await service.refreshReadiness()
  assert.equal(service.isTargetDrawn("bar-DP-1"), true)
  assert.equal(service.isTargetPresented("bar-DP-1"), true)
  assert.equal(service.status.retainedTargets, 0)
})

test("adding a target retains an exact unchanged drawn target", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])

  const secondTarget = target("bar-DP-2", "hgs:bar:DP-2")
  client.inspectResults.push(
    inspection({
      generation: 3,
      presentationStates: ["attached"],
      handoff: retainedHandoff("bar-DP-1", "DP-1"),
    }),
    inspection({
      generation: 3,
      targetId: "bar-DP-2",
      namespace: "hgs:bar:DP-2",
      presentationStates: ["attached"],
    }),
  )
  const publication = await service.setDesiredTargets([target(), secondTarget])

  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.deepEqual(
    replacement.handoffs.map(({ target_id }) => target_id),
    ["bar-DP-1"],
  )
  assert.deepEqual(publication.acceptedHandoffTargetIds, ["bar-DP-1"])
  assert.equal(service.isTargetPresented("bar-DP-1"), true)
  assert.equal(service.status.retainedTargets, 1)
})

test("one monitor attachment generation retains unchanged drawn monitors", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  await service.start(options)
  client.inspectResults.push(
    inspection({
      generation: 2,
      presentationStates: ["drawn"],
    }),
    inspection({
      generation: 2,
      targetId: "bar-DP-2",
      namespace: "hgs:bar:DP-2",
      presentationStates: ["drawn"],
    }),
  )
  const secondTarget = target("bar-DP-2", "hgs:bar:DP-2")
  await service.setDesiredTargets([target(), secondTarget])

  client.inspectResults.push(
    inspection({
      generation: 3,
      presentationStates: ["attached"],
      handoff: retainedHandoff("bar-DP-1", "DP-1"),
    }),
    inspection({
      generation: 3,
      targetId: "bar-DP-2",
      namespace: "hgs:bar:DP-2",
      presentationStates: ["attached"],
      handoff: retainedHandoff("bar-DP-2", "DP-2"),
    }),
  )
  const publication = await service.setDesiredTargets(
    [attachedTarget(), secondTarget],
    { handoffTargetIds: ["bar-DP-1", "bar-DP-2"] },
  )

  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.deepEqual(
    replacement.handoffs.map(({ target_id }) => target_id),
    ["bar-DP-1", "bar-DP-2"],
  )
  assert.deepEqual(
    publication.acceptedHandoffTargetIds,
    ["bar-DP-1", "bar-DP-2"],
  )
  assert.equal(service.isTargetPresented("bar-DP-1"), true)
  assert.equal(service.isTargetPresented("bar-DP-2"), true)
  assert.equal(service.status.retainedTargets, 2)
  assert.equal(service.status.neutralTargets, 0)
})

test("a changed target cannot revoke an unchanged drawn monitor", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  await service.start(options)
  const secondTarget = target("bar-DP-2", "hgs:bar:DP-2")
  client.inspectResults.push(
    inspection({
      generation: 2,
      presentationStates: ["drawn"],
    }),
    inspection({
      generation: 2,
      targetId: "bar-DP-2",
      namespace: "hgs:bar:DP-2",
      presentationStates: ["drawn"],
    }),
  )
  await service.setDesiredTargets([target(), secondTarget])

  client.inspectResults.push(
    inspection({
      generation: 3,
      presentationStates: ["attached"],
    }),
    inspection({
      generation: 3,
      targetId: "bar-DP-2",
      namespace: "hgs:bar:DP-2",
      presentationStates: ["attached"],
      handoff: retainedHandoff("bar-DP-2", "DP-2"),
    }),
  )
  await service.setDesiredTargets([attachedTarget(), secondTarget])

  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.deepEqual(
    replacement.handoffs.map(({ target_id }) => target_id),
    ["bar-DP-2"],
  )
  assert.equal(service.isTargetPresented("bar-DP-2"), true)
  assert.equal(service.status.retainedTargets, 1)
})

test("capability-gated morph returns authoritative compositor timing", async () => {
  const { service, client, options } = harness()
  enablePresentationMorphs(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  client.inspectResults.push(inspection({
    generation: 3,
    presentationStates: ["attached"],
    handoff: retainedHandoff("bar-DP-1", "DP-1"),
  }))
  const publication = await service.setDesiredTargets(
    [attachedTarget()],
    {
      handoffTargetIds: ["bar-DP-1"],
      morphs: [{
        targetId: "bar-DP-1",
        transitionId: "dash-morph-1",
        durationMs: 240,
        easing: "ease-out-cubic",
      }],
    },
  )
  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.deepEqual(replacement.handoffs[0].morph, {
    transition_id: "dash-morph-1",
    duration_ms: 240,
    easing: "ease-out-cubic",
    anchor: "compositor-monotonic",
  })
  assert.equal(service.status.presentationMorphSupported, true)
  assert.equal(publication.acceptedMorphs.length, 1)
  assert.equal(publication.acceptedMorphs[0].transitionId, "dash-morph-1")
  assert.deepEqual(publication.acceptedMorphs[0].destination, {
    rect: { x: 0, y: 0, width: 1280, height: 44 },
    radius: 0,
  })
})

test("rapid reversal supersedes an in-flight morph without dropping continuity", async () => {
  const { service, client, options } = harness()
  enablePresentationMorphs(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])

  const firstReplacement = deferred()
  client.replaceResults.push(firstReplacement.promise)
  const attaching = service.setDesiredTargets(
    [attachedTarget()],
    {
      handoffTargetIds: ["bar-DP-1"],
      morphs: [{
        targetId: "bar-DP-1",
        transitionId: "dash-morph-attach",
        durationMs: 240,
        easing: "ease-out-cubic",
      }],
    },
  )
  await Promise.resolve()
  const restoring = service.setDesiredTargets(
    [target()],
    {
      handoffTargetIds: ["bar-DP-1"],
      morphs: [{
        targetId: "bar-DP-1",
        transitionId: "dash-morph-restore",
        durationMs: 240,
        easing: "ease-out-cubic",
      }],
    },
  )
  firstReplacement.resolve(ok({
    owner: "client:hyprglassshell:session-1",
    generation: 3,
    expiresAtMs: 3_000,
    handoffs: [{
      ...retainedHandoff("bar-DP-1", "DP-1", 2, 3),
      morph: {
        transitionId: "dash-morph-attach",
        state: "active",
        anchorMs: 1_000,
        durationMs: 240,
        easing: "ease-out-cubic",
        source: {
          rect: { x: 12, y: 8, width: 1256, height: 44 },
          radius: 18,
        },
        destination: {
          rect: { x: 0, y: 0, width: 1280, height: 44 },
          radius: 0,
        },
      },
    }],
  }))
  const [, restored] = await Promise.all([attaching, restoring])
  const replacements = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .slice(-2)
  assert.equal(replacements[0].replacement.generation, 3)
  assert.equal(
    replacements[0].replacement.handoffs[0].morph.transition_id,
    "dash-morph-attach",
  )
  assert.equal(replacements[1].replacement.generation, 4)
  assert.equal(replacements[1].replacement.handoffs[0].source_generation, 3)
  assert.equal(
    replacements[1].replacement.handoffs[0].morph.transition_id,
    "dash-morph-restore",
  )
  assert.equal(restored.acceptedMorphs[0].transitionId, "dash-morph-restore")
})

test("output-local morph is serialized only when the plugin advertises it", async () => {
  const { service, client, options } = harness()
  enableOutputLocalPresentationMorphs(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  client.inspectResults.push(inspection({
    generation: 3,
    presentationStates: ["attached"],
    handoff: retainedHandoff("bar-DP-1", "DP-1"),
  }))
  const source = {
    rect: { x: 12, y: 48, width: 1256, height: 44 },
    radius: 18,
  }
  const destination = {
    rect: { x: 0, y: 56, width: 1280, height: 44 },
    radius: 0,
  }
  const publication = await service.setDesiredTargets(
    [attachedTarget()],
    {
      handoffTargetIds: ["bar-DP-1"],
      morphs: [{
        targetId: "bar-DP-1",
        transitionId: "dash-bottom-attach",
        durationMs: 240,
        easing: "ease-out-cubic",
        coordinateSpace: "output-local",
        source,
        destination,
      }],
    },
  )
  const wire = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement.handoffs[0].morph
  assert.deepEqual(wire, {
    transition_id: "dash-bottom-attach",
    duration_ms: 240,
    easing: "ease-out-cubic",
    anchor: "compositor-monotonic",
    coordinate_space: "output-local",
    source,
    destination,
  })
  assert.equal(service.status.presentationOutputLocalMorphSupported, true)
  assert.deepEqual(publication.acceptedMorphs[0].source, source)
  assert.deepEqual(publication.acceptedMorphs[0].destination, destination)
  assert.equal(publication.acceptedMorphs[0].coordinateSpace, "output-local")
})

test("capability-gated visibility transition returns compositor timing", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  enableVisibilityTransitions(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])

  const publication = await service.setDesiredTargets(
    [target()],
    {
      handoffTargetIds: ["bar-DP-1"],
      visibilityTransitions: [{
        targetId: "bar-DP-1",
        transitionId: "hide-1",
        direction: "hide",
        edge: "top",
        sourceRect: { x: 12, y: 8, width: 1256, height: 44 },
        sourceRadius: 18,
        travel: 52,
        durationMs: 220,
        easing: "ease-out-cubic",
        output: "DP-1",
        namespace: "hgs:bar:DP-1",
      }],
    },
  )
  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.equal(service.status.visibilityTransitionSupported, true)
  assert.equal(replacement.visibility_transitions.length, 1)
  assert.equal(
    replacement.visibility_transitions[0].activation,
    "first-successful-draw",
  )
  assert.equal(
    publication.acceptedVisibilityTransitions[0].transitionId,
    "hide-1",
  )
  assert.equal(
    publication.acceptedVisibilityTransitions[0].anchorMs,
    1_000,
  )
})

test("a visibility transition outlives the presentation handoff budget", async () => {
  // A reveal has to create a layer surface, have the compositor map it, and
  // reach a first successful draw before the transition can anchor. Reusing the
  // 750ms handoff budget expired most reveals before that could happen, so the
  // panel snapped in without glass.
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  enableVisibilityTransitions(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])

  await service.setDesiredTargets(
    [target()],
    {
      handoffTargetIds: ["bar-DP-1"],
      visibilityTransitions: [{
        targetId: "bar-DP-1",
        transitionId: "reveal-1",
        direction: "reveal",
        edge: "top",
        sourceRect: { x: 12, y: 8, width: 1256, height: 44 },
        sourceRadius: 18,
        travel: 52,
        durationMs: 220,
        easing: "ease-out-cubic",
        output: "DP-1",
        namespace: "hgs:bar:DP-1",
      }],
    },
  )
  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  const visibilityTimeout =
    replacement.visibility_transitions[0].timeout_ms
  const handoffTimeout = replacement.handoffs[0].timeout_ms
  assert.equal(handoffTimeout, 750)
  assert.ok(
    visibilityTimeout > handoffTimeout,
    `visibility timeout ${visibilityTimeout} must exceed the handoff budget`,
  )
  // The plugin validates this field against the limit it advertises for
  // presentation handoffs, so it may never exceed that.
  assert.ok(visibilityTimeout <= 2_000)
})

test("visibility timeout is clamped to the advertised plugin limit", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  enableVisibilityTransitions(client)
  client.capabilityResult.value.presentationHandoffs.maximumTimeoutMs = 900
  await service.start(options)
  await service.setDesiredTargets([target()])

  await service.setDesiredTargets(
    [target()],
    {
      visibilityTransitions: [{
        targetId: "bar-DP-1",
        transitionId: "reveal-2",
        direction: "reveal",
        edge: "top",
        sourceRect: { x: 12, y: 8, width: 1256, height: 44 },
        sourceRadius: 18,
        travel: 52,
        durationMs: 220,
        easing: "ease-out-cubic",
        output: "DP-1",
        namespace: "hgs:bar:DP-1",
      }],
    },
  )
  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.equal(replacement.visibility_transitions[0].timeout_ms, 900)
})

test("completed first-draw visibility remains an authoritative acceptance", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  enableVisibilityTransitions(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])

  const completed = {
    targetId: "bar-DP-1",
    transitionId: "reveal-completed",
    sourceGeneration: 2,
    successorGeneration: 3,
    direction: "reveal",
    state: "completed",
    anchorMs: 1_000,
    durationMs: 220,
    easing: "ease-out-cubic",
    activation: "first-successful-draw",
    startingProgress: 0,
    sourceOffset: { x: 0, y: -52 },
    destinationOffset: { x: 0, y: 0 },
    sourceOpacity: 0,
    destinationOpacity: 1,
    output: "DP-1",
    outputGeneration: 1,
    detail: "visibility transition completed",
  }
  client.replaceResults.push(ok({
    owner: "client:hyprglassshell:session-1",
    generation: 3,
    expiresAtMs: 3_000,
    handoffs: [{
      ...retainedHandoff("bar-DP-1", "DP-1"),
      successorGeneration: 3,
    }],
    visibilityTransitions: [{
      ...completed,
      state: "armed",
      anchorMs: 0,
      detail: "waiting for first successful successor draw",
    }],
  }))
  client.inspectResults.push(
    inspection({
      generation: 3,
      state: "drawn",
      presentationStates: ["drawn"],
      visibilityTransition: completed,
    }),
    inspection({
      generation: 3,
      state: "drawn",
      presentationStates: ["drawn"],
      visibilityTransition: completed,
    }),
  )

  const publication = await service.setDesiredTargets(
    [target()],
    {
      handoffTargetIds: ["bar-DP-1"],
      visibilityTransitions: [{
        targetId: "bar-DP-1",
        transitionId: "reveal-completed",
        direction: "reveal",
        edge: "top",
        sourceRect: { x: 12, y: 8, width: 1256, height: 44 },
        sourceRadius: 18,
        travel: 52,
        durationMs: 220,
        easing: "ease-out-cubic",
        output: "DP-1",
        namespace: "hgs:bar:DP-1",
      }],
    },
  )

  assert.equal(
    publication.acceptedVisibilityTransitions.length,
    1,
    JSON.stringify(client.calls.slice(-4)),
  )
  assert.equal(
    publication.acceptedVisibilityTransitions[0].state,
    "completed",
  )
  assert.equal(
    publication.acceptedVisibilityTransitions[0].transitionId,
    "reveal-completed",
  )
})

test("older plugins never receive visibility transition fields", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  const before = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  ).length
  const publication = await service.setDesiredTargets(
    [target()],
    {
      visibilityTransitions: [{
        targetId: "bar-DP-1",
        transitionId: "hide-unsupported",
        direction: "hide",
        edge: "top",
        sourceRect: { x: 12, y: 8, width: 1256, height: 44 },
        sourceRadius: 18,
        travel: 52,
        durationMs: 220,
        easing: "ease-out-cubic",
        output: "DP-1",
        namespace: "hgs:bar:DP-1",
      }],
    },
  )
  const replacements = client.calls.filter(
    ({ operation }) => operation === "session.replace",
  )
  assert.equal(replacements.length, before)
  assert.deepEqual(publication.acceptedVisibilityTransitions, [])
})

test("rejected visibility transition retries without the extension", async () => {
  const { service, client, options } = harness()
  enableVisibilityTransitions(client)
  await service.start(options)
  await service.setDesiredTargets([target()])
  client.replaceResults.push(
    failed("unsupported-operation", "visibility rejected"),
  )
  const publication = await service.setDesiredTargets(
    [target()],
    {
      visibilityTransitions: [{
        targetId: "bar-DP-1",
        transitionId: "hide-rejected",
        direction: "hide",
        edge: "top",
        sourceRect: { x: 12, y: 8, width: 1256, height: 44 },
        sourceRadius: 18,
        travel: 52,
        durationMs: 220,
        easing: "ease-out-cubic",
        output: "DP-1",
        namespace: "hgs:bar:DP-1",
      }],
    },
  )
  const replacements = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .slice(-2)
  assert.equal(replacements[0].replacement.visibility_transitions.length, 1)
  assert.equal(
    "visibility_transitions" in replacements[1].replacement,
    false,
  )
  assert.deepEqual(publication.acceptedVisibilityTransitions, [])
})

test("visibility rejection preserves valid monitor presentation handoffs", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  enableVisibilityTransitions(client)
  await service.start(options)
  client.inspectResults.push(
    inspection({
      generation: 2,
      presentationStates: ["drawn"],
    }),
    inspection({
      generation: 2,
      targetId: "bar-DP-2",
      namespace: "hgs:bar:DP-2",
      presentationStates: ["drawn"],
    }),
  )
  const secondTarget = target("bar-DP-2", "hgs:bar:DP-2")
  await service.setDesiredTargets([target(), secondTarget])

  client.replaceResults.push(
    failed("unsupported-operation", "visibility rejected"),
  )
  client.inspectResults.push(
    inspection({
      generation: 3,
      presentationStates: ["attached"],
      handoff: retainedHandoff("bar-DP-1", "DP-1"),
    }),
    inspection({
      generation: 3,
      targetId: "bar-DP-2",
      namespace: "hgs:bar:DP-2",
      presentationStates: ["attached"],
      handoff: retainedHandoff("bar-DP-2", "DP-2"),
    }),
  )
  const publication = await service.setDesiredTargets(
    [target(), secondTarget],
    {
      handoffTargetIds: ["bar-DP-1", "bar-DP-2"],
      visibilityTransitions: [{
        targetId: "bar-DP-1",
        transitionId: "hide-rejected-with-handoffs",
        direction: "hide",
        edge: "top",
        sourceRect: { x: 12, y: 8, width: 1256, height: 44 },
        sourceRadius: 18,
        travel: 52,
        durationMs: 220,
        easing: "ease-out-cubic",
        output: "DP-1",
        namespace: "hgs:bar:DP-1",
      }],
    },
  )

  const replacements = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .slice(-2)
  assert.equal(replacements[0].replacement.visibility_transitions.length, 1)
  assert.deepEqual(
    replacements[0].replacement.handoffs.map(({ target_id }) => target_id),
    ["bar-DP-1", "bar-DP-2"],
  )
  assert.equal(
    "visibility_transitions" in replacements[1].replacement,
    false,
  )
  assert.deepEqual(
    replacements[1].replacement.handoffs.map(({ target_id }) => target_id),
    ["bar-DP-1", "bar-DP-2"],
  )
  assert.deepEqual(
    publication.acceptedHandoffTargetIds,
    ["bar-DP-1", "bar-DP-2"],
  )
  assert.deepEqual(publication.acceptedVisibilityTransitions, [])
  assert.equal(service.isTargetPresented("bar-DP-1"), true)
  assert.equal(service.isTargetPresented("bar-DP-2"), true)
  assert.equal(service.status.neutralTargets, 0)
})

test("old morph capability omits unsupported output-local fields", async () => {
  const { service, client, options } = harness()
  enablePresentationMorphs(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  client.inspectResults.push(inspection({
    generation: 3,
    presentationStates: ["attached"],
    handoff: retainedHandoff("bar-DP-1", "DP-1"),
  }))
  await service.setDesiredTargets(
    [attachedTarget()],
    {
      handoffTargetIds: ["bar-DP-1"],
      morphs: [{
        targetId: "bar-DP-1",
        transitionId: "unsupported-output-space",
        durationMs: 240,
        easing: "ease-out-cubic",
        coordinateSpace: "output-local",
        source: {
          rect: { x: 12, y: 48, width: 1256, height: 44 },
          radius: 18,
        },
        destination: {
          rect: { x: 0, y: 56, width: 1280, height: 44 },
          radius: 0,
        },
      }],
    },
  )
  const wire = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement.handoffs[0]
  assert.equal(wire.morph, undefined)
  assert.equal(service.status.presentationOutputLocalMorphSupported, false)
})

test("rejected attachment handoff retries without the extension and restores neutral", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  client.replaceResults.push(failed("unsupported-operation", "handoff rejected"))
  const publication = await service.setDesiredTargets(
    [attachedTarget()],
    { handoffTargetIds: ["bar-DP-1"] },
  )

  const replacements = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .slice(-2)
  assert.equal(replacements[0].replacement.handoffs.length, 1)
  assert.equal("handoffs" in replacements[1].replacement, false)
  assert.equal(service.isTargetPresented("bar-DP-1"), false)
  assert.equal(service.status.retainedTargets, 0)
  assert.equal(service.status.neutralTargets, 1)
  assert.deepEqual(publication.acceptedHandoffTargetIds, [])
})

test("one stale handoff cannot revoke another monitor's presentation", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  await service.start(options)
  const secondTarget = target("bar-DP-2", "hgs:bar:DP-2")
  client.inspectResults.push(
    inspection({
      generation: 2,
      presentationStates: ["drawn"],
    }),
    inspection({
      generation: 2,
      targetId: "bar-DP-2",
      namespace: "hgs:bar:DP-2",
      presentationStates: ["drawn"],
    }),
  )
  await service.setDesiredTargets([target(), secondTarget])

  client.replaceResults.push(failed(
    "unresolved-target",
    "handoff predecessor is not fully drawn",
    "handoffs[0].target_id",
  ))
  client.inspectResults.push(
    inspection({
      generation: 3,
      presentationStates: ["attached"],
    }),
    inspection({
      generation: 3,
      targetId: "bar-DP-2",
      namespace: "hgs:bar:DP-2",
      presentationStates: ["attached"],
      handoff: retainedHandoff("bar-DP-2", "DP-2"),
    }),
  )
  const publication = await service.setDesiredTargets(
    [attachedTarget(), secondTarget],
    { handoffTargetIds: ["bar-DP-1", "bar-DP-2"] },
  )

  const replacements = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .slice(-2)
  assert.deepEqual(
    replacements[0].replacement.handoffs.map(({ target_id }) => target_id),
    ["bar-DP-1", "bar-DP-2"],
  )
  assert.deepEqual(
    replacements[1].replacement.handoffs.map(({ target_id }) => target_id),
    ["bar-DP-2"],
  )
  assert.deepEqual(publication.acceptedHandoffTargetIds, ["bar-DP-2"])
  assert.equal(service.isTargetPresented("bar-DP-2"), true)
  assert.equal(service.status.retainedTargets, 1)
  assert.equal(service.status.neutralTargets, 1)
})

test("older plugins never receive presentation handoff fields", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  const publication = await service.setDesiredTargets(
    [attachedTarget()],
    { handoffTargetIds: ["bar-DP-1"] },
  )
  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.equal("handoffs" in replacement, false)
  assert.equal(service.status.presentationHandoffSupported, false)
  assert.equal(service.isTargetPresented("bar-DP-1"), false)
  assert.deepEqual(publication.acceptedHandoffTargetIds, [])
})

test("handoff-only plugins never receive unsupported morph fields", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  const publication = await service.setDesiredTargets(
    [attachedTarget()],
    {
      handoffTargetIds: ["bar-DP-1"],
      morphs: [{
        targetId: "bar-DP-1",
        transitionId: "unsupported-morph",
        durationMs: 240,
        easing: "ease-out-cubic",
      }],
    },
  )
  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.equal(replacement.handoffs.length, 1)
  assert.equal("morph" in replacement.handoffs[0], false)
  assert.equal(publication.acceptedHandoffTargetIds[0], "bar-DP-1")
  assert.deepEqual(publication.acceptedMorphs, [])
})

test("handoff failure, plugin loss, and teardown revoke retained presentation", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  await service.start(options)
  client.inspectResults.push(inspection({
    generation: 2,
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  client.inspectResults.push(inspection({
    generation: 3,
    presentationStates: ["attached"],
    handoff: {
      targetId: "bar-DP-1",
      sourceGeneration: 2,
      successorGeneration: 3,
      expiresAtMs: 750,
      state: "retained",
      presentations: [{
        output: "DP-1",
        outputGeneration: 1,
        stage: "post-layer",
        state: "retained",
      }],
    },
  }))
  await service.setDesiredTargets(
    [attachedTarget()],
    { handoffTargetIds: ["bar-DP-1"] },
  )
  assert.equal(service.isTargetPresented("bar-DP-1"), true)

  client.inspectResults.push(inspection({
    generation: 3,
    presentationStates: ["attached"],
    handoff: {
      targetId: "bar-DP-1",
      sourceGeneration: 2,
      successorGeneration: 3,
      expiresAtMs: 750,
      state: "failed",
      presentations: [{
        output: "DP-1",
        outputGeneration: 1,
        stage: "post-layer",
        state: "failed",
      }],
    },
  }))
  await service.refreshReadiness()
  assert.equal(service.isTargetPresented("bar-DP-1"), false)
  service.notifyPluginReload()
  assert.equal(service.status.retainedTargets, 0)
  await service.stop()
  assert.equal(service.isTargetPresented("bar-DP-1"), false)
})

test("monitor target removal retains only the surviving exact surface", async () => {
  const { service, client, options } = harness()
  enablePresentationHandoffs(client)
  await service.start(options)
  client.inspectResults.push(
    inspection({ generation: 2, presentationStates: ["drawn"] }),
    inspection({
      generation: 2,
      targetId: "bar-HDMI-A-1",
      namespace: "hgs:bar:HDMI-A-1",
      presentationStates: ["drawn"],
    }),
  )
  await service.setDesiredTargets([
    target(),
    target("bar-HDMI-A-1", "hgs:bar:HDMI-A-1"),
  ])
  await service.setDesiredTargets(
    [target()],
    { handoffTargetIds: ["bar-HDMI-A-1"] },
  )
  const replacement = client.calls
    .filter(({ operation }) => operation === "session.replace")
    .at(-1).replacement
  assert.deepEqual(
    replacement.handoffs.map(({ target_id }) => target_id),
    ["bar-DP-1"],
  )
  assert.equal(
    replacement.handoffs.some(
      ({ target_id }) => target_id === "bar-HDMI-A-1",
    ),
    false,
  )
  assert.equal(service.isTargetPresented("bar-HDMI-A-1"), false)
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
  client.inspectResults.push(inspection({ presentationStates: ["drawn"] }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.phase, "target-drawn")
  assert.equal(service.isTargetDrawn("bar-DP-1"), true)
  assert.equal(service.status.fallbackRequired, false)
})

test("event notifications never authorize glass without reinspection", async () => {
  const { service, client, events, options } = harness()
  await service.start(options)
  await service.setDesiredTargets([target()])
  events.emit({
    kind: "fluid-glass",
    source: "hyprfluidglass",
    signal: "readiness",
  })
  await new Promise((resolve) => setImmediate(resolve))
  assert.equal(service.status.drawnTargets, 0)
  client.inspectResults.push(inspection({ presentationStates: ["drawn"] }))
  events.emit({
    kind: "fluid-glass",
    source: "hyprfluidglass",
    signal: "readiness",
  })
  await new Promise((resolve) => setImmediate(resolve))
  assert.equal(service.status.drawnTargets, 1)
})

for (const [name, change] of [
  ["wrong owner", { owner: "client:someone-else:session-1" }],
  ["stale generation", { generation: 1 }],
  ["wrong target", { targetId: "bar-HDMI-A-1" }],
  ["wrong namespace", { namespace: "hgs:bar:stale" }],
]) {
  test(`draw acknowledgement with ${name} remains neutral`, async () => {
    const { service, client, options } = harness()
    await service.start(options)
    client.inspectResults.push(inspection({
      ...change,
      state: "drawn",
      presentationStates: ["drawn"],
    }))
    await service.setDesiredTargets([target()])
    assert.equal(service.status.drawnTargets, 0)
    assert.equal(service.status.fallbackRequired, true)
  })
}

test("event disconnect revokes glass until authoritative reinspection", async () => {
  const { service, client, events, options } = harness()
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.drawnTargets, 1)
  events.emit({ kind: "connection", state: "disconnected" })
  assert.equal(service.status.drawnTargets, 0)
  assert.equal(service.status.phase, "degraded")
  client.inspectResults.push(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  events.emit({ kind: "connection", state: "connected" })
  await new Promise((resolve) => setImmediate(resolve))
  assert.equal(service.status.drawnTargets, 1)
  assert.equal(service.status.phase, "target-drawn")
  assert.equal(service.status.lastError, null)
})

test("per-target inspection keeps non-drawn monitors neutral", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(
    inspection({ state: "drawn", presentationStates: ["drawn"] }),
    inspection({
      targetId: "bar-HDMI-A-1",
      namespace: "hgs:bar:HDMI-A-1",
      presentationStates: ["capture-ready"],
    }),
  )
  await service.setDesiredTargets([
    target(),
    target("bar-HDMI-A-1", "hgs:bar:HDMI-A-1"),
  ])
  assert.equal(service.isTargetDrawn("bar-DP-1"), true)
  assert.equal(service.isTargetDrawn("bar-HDMI-A-1"), false)
  assert.equal(service.status.drawnTargets, 1)
  assert.equal(service.status.neutralTargets, 1)
})

test("rapid desired-state changes coalesce behind an in-flight generation", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  const first = deferred()
  client.replaceResults.push(first.promise)
  const updateA = service.setDesiredTargets([target("a", "hgs:bar:a")])
  const updateB = service.setDesiredTargets([target("b", "hgs:bar:b")])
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
  client.inspectResults.push(inspection({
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
    ["bar-DP-1"],
  )
})

test("plugin reload during inspection ignores the stale result", async () => {
  const { service, client, scheduler, options } = harness()
  await service.start(options)
  const staleInspection = deferred()
  client.inspectResults.push(staleInspection.promise)
  const publishing = service.setDesiredTargets([target()])
  await Promise.resolve()

  service.notifyPluginReload()
  await scheduler.runNext()
  assert.equal(service.status.activeGeneration, 0)

  staleInspection.resolve(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await publishing
  await new Promise((resolve) => setImmediate(resolve))
  assert.equal(service.status.activeGeneration, 1)
  assert.equal(service.status.drawnTargets, 0)
  assert.equal(service.status.phase, "awaiting-draw-acknowledgement")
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
    ["bar-DP-1"],
  )
})

test("current non-drawn inspection immediately restores fallback", async () => {
  const { service, client, events, options } = harness()
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.fallbackRequired, false)
  client.inspectResults.push(inspection({
    state: "detached",
    presentationStates: ["detached"],
  }))
  events.emit({
    kind: "fluid-glass",
    source: "hgsglass",
    signal: "readiness",
  })
  await new Promise((resolve) => setImmediate(resolve))
  assert.equal(service.status.drawnTargets, 0)
  assert.equal(service.status.fallbackRequired, true)
  assert.equal(service.status.phase, "awaiting-draw-acknowledgement")
})

test("terminal target state reports a safe error and stops polling", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "shader-failed",
    presentationStates: ["shader-failed"],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.drawnTargets, 0)
  assert.equal(service.status.lastSynchronization, "terminal-target-failure")
  assert.equal(service.status.lastError.code, "terminal-target-failure")
})

test("unresolved targets remain in the resolution phase", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "unresolved",
    presentationStates: [],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.phase, "awaiting-target-resolution")
  assert.equal(service.status.fallbackRequired, true)
})

test("an inactive target is reported instead of read as still resolving", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "inactive",
    detail: "target intersects no current output",
    presentationStates: [],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.inactiveTargets, 1)
  assert.equal(service.status.lastSynchronization, "targets-inactive")
  // The old reading of this response — accepted with no presentations — is
  // what made the shell wait for a draw that could never arrive.
  assert.notEqual(service.status.lastSynchronization, "awaiting-resolution")
  assert.equal(service.status.fallbackRequired, true)
})

test("a target that becomes drawable clears its inactivity", async () => {
  const { service, client, events, options } = harness()
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "inactive",
    detail: "target intersects no current output",
    presentationStates: [],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.status.inactiveTargets, 1)
  client.inspectResults.push(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  events.emit({ kind: "fluid-glass", source: "hgsglass", signal: "readiness" })
  await new Promise((resolve) => setImmediate(resolve))
  assert.equal(service.status.inactiveTargets, 0)
  assert.equal(service.status.lastSynchronization, "drawn")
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
  assert.equal(service.status.drawnTargets, 0)
  assert.equal(service.status.fallbackRequired, true)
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
    owner: "client:hyprglassshell:session-1",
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

test("removing and recreating the same target revokes stale draw readiness", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  client.inspectResults.push(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await service.setDesiredTargets([target()])
  assert.equal(service.isTargetDrawn("bar-DP-1"), true)

  await service.setDesiredTargets([])
  await service.setDesiredTargets([target()])

  assert.equal(service.isTargetDrawn("bar-DP-1"), false)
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
      target("one", "hgs:bar:DP-1"),
      target("two", "hgs:bar:DP-1"),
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

test("shutdown during inspection prevents stale draw authorization", async () => {
  const { service, client, options } = harness()
  await service.start(options)
  const inspecting = deferred()
  client.inspectResults.push(inspecting.promise)
  const publishing = service.setDesiredTargets([target()])
  await Promise.resolve()
  await service.stop()
  inspecting.resolve(inspection({
    state: "drawn",
    presentationStates: ["drawn"],
  }))
  await publishing
  assert.equal(service.status.phase, "closed")
  assert.equal(service.status.drawnTargets, 0)
})

test("ownership tokens never enter diagnostic records", async () => {
  const { service, records, options } = harness()
  await service.start(options)
  await service.stop()
  const serialized = JSON.stringify(records)
  assert.equal(serialized.includes("token-1"), false)
})
