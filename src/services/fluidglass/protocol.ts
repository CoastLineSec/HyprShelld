import type {
  FluidGlassCapabilities,
  FluidGlassError,
  FluidGlassPresentationHandoff,
  FluidGlassReadiness,
  FluidGlassReadinessEvent,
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

function parseMorphEndpoint(value: unknown) {
  const rect = isObject(value) ? value.rect : null
  if (
    !isObject(value) ||
    !isObject(rect) ||
    !finiteNumber(rect.x) ||
    !finiteNumber(rect.y) ||
    !finiteNumber(rect.width) ||
    !finiteNumber(rect.height) ||
    rect.width <= 0 ||
    rect.height <= 0 ||
    !finiteNumber(value.radius) ||
    value.radius < 0
  ) {
    return null
  }
  return Object.freeze({
    rect: Object.freeze({
      x: rect.x,
      y: rect.y,
      width: rect.width,
      height: rect.height,
    }),
    radius: value.radius,
  })
}

function parseHandoff(value: unknown): FluidGlassPresentationHandoff | null {
  if (
    !isObject(value) ||
    typeof value.target_id !== "string" ||
    value.target_id.length === 0 ||
    !finiteInteger(value.source_generation) ||
    !finiteInteger(value.successor_generation) ||
    !finiteInteger(value.expires_at_ms) ||
    !["retained", "completed", "failed"].includes(String(value.state)) ||
    !Array.isArray(value.presentations)
  ) {
    return null
  }
  const presentations: FluidGlassPresentationHandoff["presentations"][number][] = []
  for (const presentation of value.presentations) {
    if (
      !isObject(presentation) ||
      typeof presentation.output !== "string" ||
      presentation.output.length === 0 ||
      !finiteInteger(presentation.output_generation) ||
      typeof presentation.stage !== "string" ||
      !["retained", "completed", "failed"].includes(String(presentation.state))
    ) {
      return null
    }
    presentations.push(Object.freeze({
      output: presentation.output,
      outputGeneration: presentation.output_generation,
      stage: presentation.stage,
      state: presentation.state as "retained" | "completed" | "failed",
    }))
  }
  let morph: FluidGlassPresentationHandoff["morph"] = null
  if (value.morph !== undefined && value.morph !== null) {
    const raw = value.morph
    const source = isObject(raw) ? parseMorphEndpoint(raw.source) : null
    const destination = isObject(raw)
      ? parseMorphEndpoint(raw.destination)
      : null
    if (
      !isObject(raw) ||
      typeof raw.transition_id !== "string" ||
      raw.transition_id.length === 0 ||
      !["active", "settling", "completed", "failed"].includes(
        String(raw.state),
      ) ||
      !["surface-local", "output-local"].includes(
        String(raw.coordinate_space ?? "surface-local"),
      ) ||
      !finiteInteger(raw.anchor_ms) ||
      !finiteInteger(raw.duration_ms) ||
      raw.duration_ms === 0 ||
      raw.easing !== "ease-out-cubic" ||
      !source ||
      !destination
    ) {
      return null
    }
    morph = Object.freeze({
      transitionId: raw.transition_id,
      state: raw.state as "active" | "settling" | "completed" | "failed",
      coordinateSpace: (raw.coordinate_space ?? "surface-local") as
        "surface-local" | "output-local",
      anchorMs: raw.anchor_ms,
      durationMs: raw.duration_ms,
      easing: "ease-out-cubic" as const,
      source,
      destination,
    })
  }
  return Object.freeze({
    targetId: value.target_id,
    sourceGeneration: value.source_generation,
    successorGeneration: value.successor_generation,
    expiresAtMs: value.expires_at_ms,
    state: value.state as "retained" | "completed" | "failed",
    morph,
    presentations: Object.freeze(presentations),
  })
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
  let presentationHandoffs: FluidGlassCapabilities["presentationHandoffs"] = null
  if (isObject(value) && value.presentation_handoffs !== undefined) {
    const handoffs = value.presentation_handoffs
    const limits = value.limits
    const handoffTargetKinds = isObject(handoffs)
      ? stringArray(handoffs.target_kinds)
      : null
    const morph = isObject(handoffs) && isObject(handoffs.geometry_morph)
      ? handoffs.geometry_morph
      : null
    const morphShapes = morph ? stringArray(morph.shapes) : null
    const morphEasings = morph ? stringArray(morph.easings) : null
    const morphCoordinateSpaces = morph
      ? (
          stringArray(morph.coordinate_spaces) ??
            (morph.coordinate_space === "surface-local"
              ? Object.freeze(["surface-local"])
              : null)
        )
      : null
    if (
      !isObject(handoffs) ||
      handoffs.retain_until_drawn !== true ||
      !handoffTargetKinds ||
      !isObject(limits) ||
      !finiteInteger(limits.presentation_handoff_ms) ||
      limits.presentation_handoff_ms === 0
    ) {
      return protocolError(
        "invalid-response",
        "HyprFluidGlass presentation handoff capabilities are invalid",
      )
    }
    presentationHandoffs = Object.freeze({
      retainUntilDrawn: true,
      targetKinds: handoffTargetKinds,
      maximumTimeoutMs: limits.presentation_handoff_ms,
      geometryMorph: morph === null
        ? null
        : (
            morph.layer_targets === true &&
              morph.coordinate_space === "surface-local" &&
              morphCoordinateSpaces &&
              morphCoordinateSpaces.includes("surface-local") &&
              morphCoordinateSpaces.every((space) =>
                space === "surface-local" || space === "output-local"
              ) &&
              morphShapes &&
              morphEasings &&
              morph.anchor === "compositor-monotonic" &&
              typeof morph.reversal === "boolean" &&
              finiteInteger(limits.presentation_morph_ms) &&
              limits.presentation_morph_ms > 0
          )
          ? Object.freeze({
              layerTargets: true,
              coordinateSpace: "surface-local" as const,
              coordinateSpaces: morphCoordinateSpaces as readonly (
                "surface-local" | "output-local"
              )[],
              shapes: morphShapes,
              easings: morphEasings,
              anchor: "compositor-monotonic" as const,
              reversal: morph.reversal,
              maximumDurationMs: limits.presentation_morph_ms,
            })
          : null,
    })
  }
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
      presentationHandoffs,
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
  return {
    ok: true,
    value: Object.freeze({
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
  handoffs: readonly FluidGlassPresentationHandoff[]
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
  const rawHandoffs = value.handoffs ?? []
  if (!Array.isArray(rawHandoffs)) {
    return protocolError(
      "invalid-response",
      "HyprFluidGlass replacement handoffs have an unexpected shape",
    )
  }
  const handoffs: FluidGlassPresentationHandoff[] = []
  for (const raw of rawHandoffs) {
    const handoff = parseHandoff(raw)
    if (!handoff) {
      return protocolError(
        "invalid-response",
        "HyprFluidGlass replacement handoff is invalid",
      )
    }
    handoffs.push(handoff)
  }
  return { ok: true, value: Object.freeze({
    owner: value.owner,
    generation: value.generation,
    expiresAtMs: value.expires_at_ms,
    handoffs: Object.freeze(handoffs),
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

export function parseInspection(payload: string): FluidGlassResult<FluidGlassReadiness> {
  const envelope = parseEnvelope(payload)
  if (!envelope.ok) return envelope
  const value = envelope.value
  if (
    !isObject(value) ||
    typeof value.owner !== "string" ||
    !finiteInteger(value.generation) ||
    !isObject(value.target) ||
    typeof value.target.id !== "string" ||
    !isObject(value.target.selector) ||
    typeof value.target.selector.namespace !== "string" ||
    typeof value.state !== "string" ||
    !Array.isArray(value.presentations)
  ) {
    return protocolError("invalid-response", "HyprFluidGlass target inspection has an unexpected shape")
  }
  const presentations: Array<Readonly<{
    output: string
    outputGeneration: number
    stage: string
    state: string
    sequence: number
  }>> = []
  for (const presentation of value.presentations) {
    if (
      !isObject(presentation) ||
      typeof presentation.output !== "string" ||
      presentation.output.length === 0 ||
      !finiteInteger(presentation.output_generation) ||
      typeof presentation.stage !== "string" ||
      presentation.stage.length === 0 ||
      typeof presentation.state !== "string" ||
      !finiteInteger(presentation.sequence)
    ) {
      return protocolError("invalid-response", "HyprFluidGlass presentation readiness is invalid")
    }
    presentations.push(Object.freeze({
      output: presentation.output,
      outputGeneration: presentation.output_generation,
      stage: presentation.stage,
      state: presentation.state,
      sequence: presentation.sequence,
    }))
  }
  let handoff: FluidGlassPresentationHandoff | null = null
  if (value.handoff !== undefined && value.handoff !== null) {
    handoff = parseHandoff(value.handoff)
    if (!handoff) {
      return protocolError(
        "invalid-response",
        "HyprFluidGlass presentation handoff state is invalid",
      )
    }
  }
  return { ok: true, value: Object.freeze({
    owner: value.owner,
    generation: value.generation,
    targetId: value.target.id,
    namespace: value.target.selector.namespace,
    state: value.state,
    handoff,
    presentations: Object.freeze(presentations),
  }) }
}

export function parseReadinessEvent(
  payload: string,
): FluidGlassResult<FluidGlassReadinessEvent> {
  let value: unknown
  try {
    value = JSON.parse(payload)
  } catch {
    return protocolError("invalid-json", "HyprFluidGlass emitted malformed event JSON")
  }
  const presentation = isObject(value) ? value.presentation : null
  if (
    !isObject(value) ||
    value.version !== 2 ||
    value.event !== "target.readiness" ||
    typeof value.owner !== "string" ||
    value.owner.length === 0 ||
    !finiteInteger(value.generation) ||
    typeof value.target_id !== "string" ||
    value.target_id.length === 0 ||
    typeof value.state !== "string" ||
    !isObject(presentation) ||
    typeof presentation.output !== "string" ||
    presentation.output.length === 0 ||
    !finiteInteger(presentation.output_generation) ||
    typeof presentation.stage !== "string"
  ) {
    return protocolError(
      "invalid-response",
      "HyprFluidGlass readiness event has an unexpected shape",
    )
  }
  return {
    ok: true,
    value: Object.freeze({
      owner: value.owner,
      generation: value.generation,
      targetId: value.target_id,
      state: value.state,
      presentation: Object.freeze({
        output: presentation.output,
        outputGeneration: presentation.output_generation,
        stage: presentation.stage,
      }),
    }),
  }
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
