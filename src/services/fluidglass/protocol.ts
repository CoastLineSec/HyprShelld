import type {
  FluidGlassCapabilities,
  FluidGlassError,
  FluidGlassRuntimeStatus,
  FluidGlassResult,
  FluidGlassSession,
} from "./types.ts"

interface ResponseEnvelope {
  readonly ok: boolean
  readonly version: number
  readonly result?: unknown
  readonly error?: unknown
}

function isObject(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value)
}

function protocolError(code: string, message: string, path = ""): FluidGlassResult<never> {
  return { ok: false, error: { code, path, message } }
}

function parseEnvelope(payload: string): FluidGlassResult<unknown> {
  let value: unknown
  try {
    value = JSON.parse(payload)
  } catch {
    return protocolError("invalid-json", "HyprFluidGlass returned malformed JSON")
  }
  if (!isObject(value) || typeof value.ok !== "boolean" || value.version !== 2) {
    return protocolError("invalid-response", "HyprFluidGlass response envelope is invalid")
  }
  const envelope = value as unknown as ResponseEnvelope
  if (!envelope.ok) {
    if (
      !isObject(envelope.error) ||
      typeof envelope.error.code !== "string" ||
      typeof envelope.error.path !== "string" ||
      typeof envelope.error.message !== "string"
    ) {
      return protocolError("invalid-response", "HyprFluidGlass error envelope is invalid")
    }
    return {
      ok: false,
      error: Object.freeze({
        code: envelope.error.code,
        path: envelope.error.path,
        message: envelope.error.message,
      }),
    }
  }
  if (envelope.result === undefined) {
    return protocolError("invalid-response", "HyprFluidGlass success response has no result")
  }
  return { ok: true, value: envelope.result }
}

function stringArray(value: unknown): readonly string[] | null {
  if (!Array.isArray(value) || !value.every((entry) => typeof entry === "string")) {
    return null
  }
  return Object.freeze([...value])
}

function finiteNumber(value: unknown): value is number {
  return typeof value === "number" && Number.isFinite(value)
}

export function parseCapabilities(payload: string): FluidGlassResult<FluidGlassCapabilities> {
  const envelope = parseEnvelope(payload)
  if (!envelope.ok) return envelope
  const value = envelope.value
  const versions = isObject(value) && Array.isArray(value.protocol_versions)
    ? value.protocol_versions
    : null
  const targetKinds = isObject(value) ? stringArray(value.target_kinds) : null
  const shapes = isObject(value) ? stringArray(value.shapes) : null
  const operations = isObject(value) ? stringArray(value.operations) : null
  const liveness = isObject(value) ? value.output_liveness : null
  const outputLiveness =
    isObject(liveness) &&
    liveness.rows === true &&
    liveness.continuous === true
  const targetRows = isObject(value) ? value.target_liveness : null
  const targetLiveness =
    isObject(targetRows) &&
    targetRows.rows === true &&
    targetRows.continuous === true &&
    targetRows.session_generation === true &&
    targetRows.output_generation === true
  if (
    !isObject(value) ||
    !versions ||
    !versions.every((entry) => Number.isInteger(entry)) ||
    typeof value.rendering_ready !== "boolean" ||
    !targetKinds ||
    !shapes ||
    !operations
  ) {
    return protocolError("invalid-response", "HyprFluidGlass capabilities have an unexpected shape")
  }
  return {
    ok: true,
    value: Object.freeze({
      protocolVersions: Object.freeze([...versions]) as readonly number[],
      renderingReady: value.rendering_ready,
      targetKinds,
      shapes,
      operations,
      outputLiveness,
      targetLiveness,
    }),
  }
}

export function parseStatus(payload: string): FluidGlassResult<FluidGlassRuntimeStatus> {
  const envelope = parseEnvelope(payload)
  if (!envelope.ok) return envelope
  const value = envelope.value
  const renderer = isObject(value) ? value.renderer : null
  if (
    !isObject(renderer) ||
    typeof renderer.state !== "string" ||
    typeof renderer.rendering_ready !== "boolean"
  ) {
    return protocolError(
      "invalid-response",
      "HyprFluidGlass runtime status has an unexpected shape",
    )
  }
  let lastError: FluidGlassError | null = null
  if (renderer.last_error !== null && renderer.last_error !== undefined) {
    if (
      !isObject(renderer.last_error) ||
      typeof renderer.last_error.code !== "string" ||
      typeof renderer.last_error.path !== "string" ||
      typeof renderer.last_error.message !== "string"
    ) {
      return protocolError(
        "invalid-response",
        "HyprFluidGlass renderer error has an unexpected shape",
      )
    }
    lastError = Object.freeze({
      code: renderer.last_error.code,
      path: renderer.last_error.path,
      message: renderer.last_error.message,
    })
  }
  // The per-output liveness rows: the client contract for the glass gate.
  // Absent rows (an older plugin) parse as an empty list; a malformed row
  // rejects the response rather than feeding the gate a guess.
  const outputs: Array<{
    readonly name: string
    readonly generation: number
    readonly drawing: boolean
  }> = []
  if (isObject(value) && Array.isArray(value.outputs)) {
    for (const row of value.outputs) {
      if (
        !isObject(row) ||
        typeof row.name !== "string" ||
        row.name.length === 0 ||
        !finiteInteger(row.generation) ||
        typeof row.drawing !== "boolean"
      ) {
        return protocolError(
          "invalid-response",
          "HyprFluidGlass output liveness row has an unexpected shape",
        )
      }
      outputs.push(Object.freeze({
        name: row.name,
        generation: row.generation,
        drawing: row.drawing,
      }))
    }
  }
  const targets: Array<FluidGlassRuntimeStatus["targets"][number]> = []
  if (isObject(value) && Array.isArray(value.target_liveness)) {
    for (const row of value.target_liveness) {
      if (
        !isObject(row) ||
        typeof row.owner !== "string" ||
        row.owner.length === 0 ||
        !finiteInteger(row.session_generation) ||
        typeof row.target_id !== "string" ||
        row.target_id.length === 0 ||
        typeof row.state !== "string" ||
        !Array.isArray(row.presentations)
      ) {
        return protocolError(
          "invalid-response",
          "HyprFluidGlass target liveness row has an unexpected shape",
        )
      }
      const presentations: Array<
        FluidGlassRuntimeStatus["targets"][number]["presentations"][number]
      > = []
      for (const presentation of row.presentations) {
        if (
          !isObject(presentation) ||
          typeof presentation.output !== "string" ||
          presentation.output.length === 0 ||
          !finiteInteger(presentation.output_generation) ||
          typeof presentation.state !== "string" ||
          typeof presentation.drawing !== "boolean"
        ) {
          return protocolError(
            "invalid-response",
            "HyprFluidGlass target presentation liveness has an unexpected shape",
          )
        }
        presentations.push(Object.freeze({
          output: presentation.output,
          outputGeneration: presentation.output_generation,
          state: presentation.state,
          drawing: presentation.drawing,
        }))
      }
      targets.push(Object.freeze({
        owner: row.owner,
        sessionGeneration: row.session_generation,
        targetId: row.target_id,
        state: row.state,
        presentations: Object.freeze(presentations),
      }))
    }
  }
  return {
    ok: true,
    value: Object.freeze({
      outputs: Object.freeze(outputs),
      targets: Object.freeze(targets),
      renderer: Object.freeze({
        state: renderer.state,
        renderingReady: renderer.rendering_ready,
        lastError,
      }),
    }),
  }
}

function finiteInteger(value: unknown): value is number {
  return typeof value === "number" && Number.isSafeInteger(value) && value >= 0
}

export function parseSession(payload: string): FluidGlassResult<FluidGlassSession> {
  const envelope = parseEnvelope(payload)
  if (!envelope.ok) return envelope
  const value = envelope.value
  if (
    !isObject(value) ||
    typeof value.session_id !== "string" ||
    value.session_id.length === 0 ||
    typeof value.token !== "string" ||
    value.token.length === 0 ||
    !finiteInteger(value.generation) ||
    !finiteInteger(value.lease_ms) ||
    value.lease_ms === 0 ||
    !finiteInteger(value.expires_at_ms)
  ) {
    return protocolError("invalid-response", "HyprFluidGlass session response has an unexpected shape")
  }
  return {
    ok: true,
    value: Object.freeze({
      sessionId: value.session_id,
      token: value.token,
      generation: value.generation,
      leaseMs: value.lease_ms,
      expiresAtMs: value.expires_at_ms,
    }),
  }
}

export function parseReplacement(payload: string): FluidGlassResult<Readonly<{
  owner: string
  generation: number
  expiresAtMs: number
}>> {
  const envelope = parseEnvelope(payload)
  if (!envelope.ok) return envelope
  const value = envelope.value
  if (
    !isObject(value) ||
    typeof value.owner !== "string" ||
    value.owner.length === 0 ||
    !finiteInteger(value.generation) ||
    !finiteInteger(value.expires_at_ms)
  ) {
    return protocolError("invalid-response", "HyprFluidGlass replacement response has an unexpected shape")
  }
  return { ok: true, value: Object.freeze({
    owner: value.owner,
    generation: value.generation,
    expiresAtMs: value.expires_at_ms,
  }) }
}

export function parseHeartbeat(payload: string): FluidGlassResult<Readonly<{
  sessionId: string
  generation: number
  leaseMs: number
  expiresAtMs: number
}>> {
  const envelope = parseEnvelope(payload)
  if (!envelope.ok) return envelope
  const value = envelope.value
  if (
    !isObject(value) ||
    typeof value.session_id !== "string" ||
    value.session_id.length === 0 ||
    !finiteInteger(value.generation) ||
    !finiteInteger(value.lease_ms) ||
    value.lease_ms === 0 ||
    !finiteInteger(value.expires_at_ms)
  ) {
    return protocolError("invalid-response", "HyprFluidGlass heartbeat response has an unexpected shape")
  }
  return { ok: true, value: Object.freeze({
    sessionId: value.session_id,
    generation: value.generation,
    leaseMs: value.lease_ms,
    expiresAtMs: value.expires_at_ms,
  }) }
}

export function parseClose(payload: string): FluidGlassResult<Readonly<{ closed: boolean }>> {
  const envelope = parseEnvelope(payload)
  if (!envelope.ok) return envelope
  if (!isObject(envelope.value) || envelope.value.closed !== true) {
    return protocolError("invalid-response", "HyprFluidGlass close response has an unexpected shape")
  }
  return { ok: true, value: Object.freeze({ closed: true }) }
}

export function transportFailure(
  code: string,
  message: string,
): FluidGlassResult<never> {
  return protocolError(code, message)
}
