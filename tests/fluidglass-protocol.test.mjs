import assert from "node:assert/strict"
import test from "node:test"

import { FluidGlassClient } from "../src/services/fluidglass/FluidGlassClient.ts"
import {
  parseCapabilities,
  parseClose,
  parseHeartbeat,
  parseInspection,
  parseReadinessEvent,
  parseReplacement,
  parseSession,
  parseStatus,
} from "../src/services/fluidglass/protocol.ts"
import { HyprctlFluidGlassTransport } from "../src/services/fluidglass/transport.ts"

function success(result) {
  return JSON.stringify({ ok: true, version: 2, result })
}

test("parses the authoritative v2 capability response", () => {
  const parsed = parseCapabilities(
    success({
      protocol_versions: [2],
      rendering_ready: true,
      target_kinds: ["window", "layer", "region"],
      shapes: ["rounded-rect", "ring", "compound"],
      operations: [
        "capabilities",
        "status",
        "session.open",
        "session.replace",
        "session.heartbeat",
        "session.close",
        "target.inspect",
      ],
      limits: { sessions: 64 },
    }),
  )
  assert.equal(parsed.ok, true)
  assert.equal(parsed.value.renderingReady, true)
  assert.deepEqual(parsed.value.protocolVersions, [2])
  assert.equal(parsed.value.presentationHandoffs, null)
})

test("parses presentation handoff capabilities", () => {
  const parsed = parseCapabilities(
    success({
      protocol_versions: [2],
      rendering_ready: true,
      target_kinds: ["layer"],
      shapes: ["rounded-rect"],
      operations: ["session.replace"],
      presentation_handoffs: {
        retain_until_drawn: true,
        target_kinds: ["layer"],
      },
      limits: { presentation_handoff_ms: 2000 },
    }),
  )
  assert.equal(parsed.ok, true)
  assert.deepEqual(parsed.value.presentationHandoffs, {
    retainUntilDrawn: true,
    targetKinds: ["layer"],
    maximumTimeoutMs: 2000,
    geometryMorph: null,
  })
})

test("parses the additive layer geometry morph capability", () => {
  const parsed = parseCapabilities(
    success({
      protocol_versions: [2],
      rendering_ready: true,
      target_kinds: ["layer"],
      shapes: ["rounded-rect"],
      operations: ["session.replace"],
      presentation_handoffs: {
        retain_until_drawn: true,
        target_kinds: ["layer"],
        geometry_morph: {
          layer_targets: true,
          coordinate_space: "surface-local",
          shapes: ["rounded-rect-uniform-radius"],
          easings: ["ease-out-cubic"],
          anchor: "compositor-monotonic",
          reversal: true,
        },
      },
      limits: {
        presentation_handoff_ms: 2000,
        presentation_morph_ms: 1000,
      },
    }),
  )
  assert.equal(parsed.ok, true)
  assert.deepEqual(
    parsed.value.presentationHandoffs.geometryMorph,
    {
      layerTargets: true,
      coordinateSpace: "surface-local",
      coordinateSpaces: ["surface-local"],
      shapes: ["rounded-rect-uniform-radius"],
      easings: ["ease-out-cubic"],
      anchor: "compositor-monotonic",
      reversal: true,
      maximumDurationMs: 1000,
    },
  )
})

test("parses additive output-local geometry morph support", () => {
  const parsed = parseCapabilities(
    success({
      protocol_versions: [2],
      rendering_ready: true,
      target_kinds: ["layer"],
      shapes: ["rounded-rect"],
      operations: ["session.replace"],
      presentation_handoffs: {
        retain_until_drawn: true,
        target_kinds: ["layer"],
        geometry_morph: {
          layer_targets: true,
          coordinate_space: "surface-local",
          coordinate_spaces: ["surface-local", "output-local"],
          shapes: ["rounded-rect-uniform-radius"],
          easings: ["ease-out-cubic"],
          anchor: "compositor-monotonic",
          reversal: true,
        },
      },
      limits: {
        presentation_handoff_ms: 2000,
        presentation_morph_ms: 1000,
      },
    }),
  )
  assert.equal(parsed.ok, true)
  assert.deepEqual(
    parsed.value.presentationHandoffs.geometryMorph.coordinateSpaces,
    ["surface-local", "output-local"],
  )
})

test("rejects morph capability lists that omit the baseline coordinate space", () => {
  const parsed = parseCapabilities(
    success({
      protocol_versions: [2],
      rendering_ready: true,
      target_kinds: ["layer"],
      shapes: ["rounded-rect"],
      presentation_handoffs: {
        retain_until_drawn: true,
        target_kinds: ["layer"],
        geometry_morph: {
          layer_targets: true,
          coordinate_space: "surface-local",
          coordinate_spaces: ["output-local"],
          shapes: ["rounded-rect-uniform-radius"],
          easings: ["ease-out-cubic"],
          anchor: "compositor-monotonic",
          reversal: true,
        },
      },
      limits: {
        maximum_handoff_targets: 16,
        maximum_handoff_timeout_ms: 1000,
      },
    }),
  )
  assert.equal(parsed.ok, false)
})

test("parses first-draw-anchored visibility transition capability", () => {
  const parsed = parseCapabilities(success({
    protocol_versions: [2],
    rendering_ready: true,
    target_kinds: ["layer"],
    shapes: ["rounded-rect"],
    operations: ["session.replace", "target.inspect"],
    visibility_transitions: {
      layer_targets: true,
      translation: true,
      opacity: true,
      activation: "first-successful-draw",
      anchor: "compositor-monotonic",
      easings: ["ease-out-cubic"],
      reversal: true,
      supersession: true,
    },
    limits: { visibility_transition_ms: 1000 },
  }))
  assert.equal(parsed.ok, true)
  assert.deepEqual(parsed.value.visibilityTransitions, {
    layerTargets: true,
    translation: true,
    opacity: true,
    activation: "first-successful-draw",
    anchor: "compositor-monotonic",
    easings: ["ease-out-cubic"],
    reversal: true,
    supersession: true,
    maximumDurationMs: 1000,
  })
})

test("parses visibility lifecycle independently from target readiness", () => {
  const transition = {
    target_id: "bar-DP-1",
    transition_id: "hide-1",
    source_generation: 2,
    successor_generation: 3,
    direction: "hide",
    state: "active",
    anchor_ms: 1000,
    duration_ms: 220,
    easing: "ease-out-cubic",
    activation: "first-successful-draw",
    starting_progress: 0,
    source_offset: { x: 0, y: 0 },
    destination_offset: { x: 0, y: -52 },
    source_opacity: 1,
    destination_opacity: 0,
    output: "DP-1",
    output_generation: 7,
    detail: "anchored",
  }
  const replacement = parseReplacement(success({
    owner: "client:hyprglassshell:session",
    generation: 3,
    expires_at_ms: 17000,
    visibility_transitions: [transition],
  }))
  assert.equal(replacement.ok, true)
  assert.equal(
    replacement.value.visibilityTransitions[0].state,
    "active",
  )

  const inspection = parseInspection(success({
    owner: "client:hyprglassshell:session",
    generation: 3,
    target: {
      id: "bar-DP-1",
      selector: { namespace: "hgs:bar:DP-1" },
    },
    state: "drawn",
    presentations: [],
    handoff: null,
    visibility_transition: transition,
  }))
  assert.equal(inspection.ok, true)
  assert.equal(inspection.value.state, "drawn")
  assert.equal(
    inspection.value.visibilityTransition.transitionId,
    "hide-1",
  )
})

test("preserves structured plugin errors without exposing a result", () => {
  const parsed = parseCapabilities(
    JSON.stringify({
      ok: false,
      version: 2,
      error: {
        code: "unsupported-version",
        path: "version",
        message: "protocol version must be 2",
      },
    }),
  )
  assert.deepEqual(parsed, {
    ok: false,
    error: {
      code: "unsupported-version",
      path: "version",
      message: "protocol version must be 2",
    },
  })
})

test("rejects malformed and wrong-version response envelopes", () => {
  assert.equal(parseCapabilities("{").error.code, "invalid-json")
  assert.equal(
    parseCapabilities('{"ok":true,"version":1,"result":{}}').error.code,
    "invalid-response",
  )
})

test("parses session, replacement, heartbeat, inspection, and close results", () => {
  assert.deepEqual(
    parseSession(
      success({
        session_id: "session",
        token: "secret-token",
        generation: 0,
        lease_ms: 15000,
        expires_at_ms: 16000,
      }),
    ).value,
    {
      sessionId: "session",
      token: "secret-token",
      generation: 0,
      leaseMs: 15000,
      expiresAtMs: 16000,
    },
  )
  assert.deepEqual(
    parseReplacement(
      success({
        owner: "client:hyprglassshell:session",
        generation: 1,
        expires_at_ms: 17000,
        materials: 1,
        targets: 1,
      }),
    ).value,
    {
      owner: "client:hyprglassshell:session",
      generation: 1,
      expiresAtMs: 17000,
      handoffs: [],
      visibilityTransitions: [],
    },
  )
  assert.deepEqual(
    parseHeartbeat(
      success({
        session_id: "session",
        generation: 1,
        lease_ms: 15000,
        expires_at_ms: 18000,
      }),
    ).value,
    {
      sessionId: "session",
      generation: 1,
      leaseMs: 15000,
      expiresAtMs: 18000,
    },
  )
  assert.deepEqual(
    parseInspection(
      success({
        owner: "client:hyprglassshell:session",
        generation: 1,
        target: {
          id: "bar-DP-1",
          selector: { namespace: "hgs:bar:DP-1" },
        },
        state: "accepted",
        presentations: [{
          state: "drawn",
          output: "DP-1",
          output_generation: 7,
          stage: "post-layer",
          sequence: 5,
        }],
      }),
    ).value,
    {
      owner: "client:hyprglassshell:session",
      generation: 1,
      targetId: "bar-DP-1",
      namespace: "hgs:bar:DP-1",
      state: "accepted",
      detail: null,
      handoff: null,
      visibilityTransition: null,
      presentations: [{
        output: "DP-1",
        outputGeneration: 7,
        stage: "post-layer",
        state: "drawn",
        sequence: 5,
      }],
    },
  )
  assert.deepEqual(parseClose(success({ closed: true })).value, { closed: true })
})

test("parses retained presentation state separately from readiness", () => {
  const handoff = {
    target_id: "bar-DP-1",
    source_generation: 1,
    successor_generation: 2,
    expires_at_ms: 1750,
    state: "retained",
    morph: null,
    presentations: [{
      output: "DP-1",
      output_generation: 7,
      stage: "post-layer",
      state: "retained",
      detail: "",
    }],
  }
  const replacement = parseReplacement(success({
    owner: "client:hyprglassshell:session",
    generation: 2,
    expires_at_ms: 17000,
    handoffs: [handoff],
  }))
  assert.equal(replacement.ok, true)
  assert.equal(replacement.value.handoffs[0].state, "retained")

  const inspection = parseInspection(success({
    owner: "client:hyprglassshell:session",
    generation: 2,
    target: {
      id: "bar-DP-1",
      selector: { namespace: "hgs:bar:DP-1" },
    },
    state: "accepted",
    presentations: [],
    handoff,
  }))
  assert.equal(inspection.ok, true)
  assert.equal(inspection.value.presentations.length, 0)
  assert.equal(inspection.value.handoff.state, "retained")
  assert.equal(inspection.value.handoff.successorGeneration, 2)
})

test("parses authoritative morph timing and endpoint geometry", () => {
  const parsed = parseReplacement(success({
    owner: "client:hyprglassshell:session",
    generation: 2,
    expires_at_ms: 17000,
    handoffs: [{
      target_id: "bar-DP-1",
      source_generation: 1,
      successor_generation: 2,
      expires_at_ms: 1750,
      state: "retained",
      presentations: [],
      morph: {
        transition_id: "dash-morph-1",
        state: "active",
        anchor_ms: 1000,
        duration_ms: 240,
        easing: "ease-out-cubic",
        source: {
          rect: { x: 12, y: 8, width: 776, height: 44 },
          radius: 18,
        },
        destination: {
          rect: { x: 0, y: 0, width: 800, height: 44 },
          radius: 0,
        },
      },
    }],
  }))
  assert.equal(parsed.ok, true)
  assert.equal(parsed.value.handoffs[0].morph.transitionId, "dash-morph-1")
  assert.equal(parsed.value.handoffs[0].morph.anchorMs, 1000)
  assert.deepEqual(
    parsed.value.handoffs[0].morph.destination,
    {
      rect: { x: 0, y: 0, width: 800, height: 44 },
      radius: 0,
    },
  )
})

test("parses runtime status and readiness events without secrets", () => {
  assert.deepEqual(
    parseStatus(
      success({
        renderer: {
          state: "failed",
          rendering_ready: false,
          presentations: 0,
          last_error: {
            code: "shader-failed",
            path: "renderer",
            message: "shader setup failed",
          },
        },
      }),
    ).value,
    {
      renderer: {
        state: "failed",
        renderingReady: false,
        lastError: {
          code: "shader-failed",
          path: "renderer",
          message: "shader setup failed",
        },
      },
    },
  )
  assert.deepEqual(
    parseReadinessEvent(
      JSON.stringify({
        version: 2,
        event: "target.readiness",
        owner: "client:hyprglassshell:session",
        generation: 4,
        target_id: "bar-DP-1",
        presentation: {
          output: "DP-1",
          output_generation: 7,
          stage: "post-layer",
        },
        state: "drawn",
      }),
    ).value,
    {
      owner: "client:hyprglassshell:session",
      generation: 4,
      targetId: "bar-DP-1",
      state: "drawn",
      presentation: {
        output: "DP-1",
        outputGeneration: 7,
        stage: "post-layer",
      },
    },
  )
})

test("rejects incomplete operation results", () => {
  assert.equal(parseSession(success({})).error.code, "invalid-response")
  assert.equal(parseReplacement(success({})).error.code, "invalid-response")
  assert.equal(parseHeartbeat(success({})).error.code, "invalid-response")
  assert.equal(parseInspection(success({})).error.code, "invalid-response")
  assert.equal(parseClose(success({ closed: false })).error.code, "invalid-response")
})

test("uses only the v2 hyprctl command and one JSON argument", async () => {
  const runner = {
    calls: [],
    async run(argv, options) {
      this.calls.push({ argv, options })
      return {
        ok: true,
        stdout: success({
          protocol_versions: [2],
          rendering_ready: false,
          target_kinds: ["layer"],
          shapes: ["rounded-rect"],
          operations: ["capabilities"],
        }),
        stderr: "",
        exitCode: 0,
      }
    },
  }
  const client = new FluidGlassClient(
    new HyprctlFluidGlassTransport(runner, "nested-signature", 900),
  )
  const result = await client.capabilities()
  assert.equal(result.ok, true)
  const call = runner.calls[0]
  assert.deepEqual(call.argv.slice(0, 5), [
    "hyprctl",
    "--instance",
    "nested-signature",
    "-j",
    "hyprfluidglass",
  ])
  assert.equal(call.argv.length, 6)
  assert.equal(call.options.timeoutMs, 900)
  const request = JSON.parse(call.argv[5])
  assert.equal(request.version, 2)
  assert.equal(request.operation, "capabilities")
  assert.match(request.request_id, /^hgs-/)
  assert.equal(call.argv.some((part) => part.includes("apply-json")), false)
})

test("serializes complete session generations without shell evaluation", async () => {
  const payloads = []
  const transport = {
    async send(payload) {
      payloads.push(JSON.parse(payload))
      return {
        ok: true,
        value: success({
          owner: "client:hyprglassshell:s",
          generation: 1,
          expires_at_ms: 20000,
        }),
      }
    },
  }
  const client = new FluidGlassClient(transport)
  await client.replaceSession(
    {
      sessionId: "s",
      token: "t",
      generation: 0,
      leaseMs: 15000,
      expiresAtMs: 15000,
    },
    {
      generation: 1,
      materials: {
        bar: {
          glass_level: 0.5,
          tint_enabled: true,
          tint_color: "#DCEBFF",
        },
      },
      targets: [],
      handoffs: [{
        target_id: "bar-DP-1",
        source_generation: 0,
        mode: "retain-until-drawn",
        timeout_ms: 750,
      }],
    },
  )
  assert.equal(payloads[0].operation, "session.replace")
  assert.equal(payloads[0].generation, 1)
  assert.deepEqual(payloads[0].targets, [])
  assert.deepEqual(payloads[0].handoffs, [{
    target_id: "bar-DP-1",
    source_generation: 0,
    mode: "retain-until-drawn",
    timeout_ms: 750,
  }])
  assert.equal(payloads[0].token, "t")
})

test("turns transport timeouts into typed protocol failure", async () => {
  const runner = {
    async run() {
      return {
        ok: false,
        kind: "timeout",
        message: "timed out",
        stdout: "",
        stderr: "",
        exitCode: null,
      }
    },
  }
  const result = await new FluidGlassClient(
    new HyprctlFluidGlassTransport(runner, "nested-signature"),
  ).capabilities()
  assert.equal(result.ok, false)
  assert.equal(result.error.code, "transport-timeout")
})

test("treats Hyprland's unknown dispatcher response as plugin unavailable", async () => {
  const runner = {
    async run() {
      return {
        ok: true,
        stdout: "unknown request\n",
        stderr: "",
        exitCode: 0,
      }
    },
  }
  const result = await new FluidGlassClient(
    new HyprctlFluidGlassTransport(runner, "nested-signature"),
  ).capabilities()
  assert.equal(result.ok, false)
  assert.equal(result.error.code, "transport-unavailable")
  assert.match(result.error.message, /not loaded/)
})
