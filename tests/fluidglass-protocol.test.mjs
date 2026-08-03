import assert from "node:assert/strict"
import test from "node:test"

import { FluidGlassClient } from "../src/services/fluidglass/FluidGlassClient.ts"
import {
  parseCapabilities,
  parseClose,
  parseHeartbeat,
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
      output_liveness: { rows: true, continuous: true },
      target_liveness: {
        rows: true,
        continuous: true,
        session_generation: true,
        output_generation: true,
      },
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
  assert.equal(parsed.value.outputLiveness, true)
  assert.equal(parsed.value.targetLiveness, true)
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

test("parses session, replacement, heartbeat, and close results", () => {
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
  assert.deepEqual(parseClose(success({ closed: true })).value, { closed: true })
})

test("parses runtime status without secrets", () => {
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
      outputs: [],
      targets: [],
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
})

test("parses exact target liveness without session credentials", () => {
  const parsed = parseStatus(success({
    renderer: {
      state: "active",
      rendering_ready: true,
      last_error: null,
    },
    target_liveness: [{
      owner: "client:hyprglassshell:opaque-session",
      session_generation: 4,
      target_id: "dash-dash1-DP-1",
      state: "accepted",
      presentations: [{
        output: "DP-1",
        output_generation: 9,
        state: "drawn",
        drawing: true,
      }],
    }],
  }))
  assert.equal(parsed.ok, true)
  assert.deepEqual(parsed.value.targets, [{
    owner: "client:hyprglassshell:opaque-session",
    sessionGeneration: 4,
    targetId: "dash-dash1-DP-1",
    state: "accepted",
    presentations: [{
      output: "DP-1",
      outputGeneration: 9,
      state: "drawn",
      drawing: true,
    }],
  }])
})

test("rejects malformed target liveness instead of guessing readiness", () => {
  const parsed = parseStatus(success({
    renderer: {
      state: "active",
      rendering_ready: true,
      last_error: null,
    },
    target_liveness: [{
      owner: "client:hyprglassshell:opaque-session",
      session_generation: 4,
      target_id: "dash-dash1-DP-1",
      state: "accepted",
      presentations: [{
        output: "DP-1",
        output_generation: 9,
        state: "drawn",
        drawing: "yes",
      }],
    }],
  }))
  assert.equal(parsed.ok, false)
  assert.equal(parsed.error.code, "invalid-response")
})

test("rejects incomplete operation results", () => {
  assert.equal(parseSession(success({})).error.code, "invalid-response")
  assert.equal(parseReplacement(success({})).error.code, "invalid-response")
  assert.equal(parseHeartbeat(success({})).error.code, "invalid-response")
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
    },
  )
  assert.equal(payloads[0].operation, "session.replace")
  assert.equal(payloads[0].generation, 1)
  assert.deepEqual(payloads[0].targets, [])
  assert.equal("handoffs" in payloads[0], false)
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
