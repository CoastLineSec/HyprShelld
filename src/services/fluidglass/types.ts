import type { CancellationSignal } from "../process/CommandRunner.ts"

export type FluidGlassPhase =
  | "disabled"
  | "plugin-unavailable"
  | "plugin-incompatible"
  | "renderer-not-ready"
  | "opening-session"
  | "session-active"
  | "publishing-generation"
  | "awaiting-target-resolution"
  | "awaiting-draw-acknowledgement"
  | "target-drawn"
  | "degraded"
  | "reconnecting"
  | "closing"
  | "closed"

export interface FluidGlassCapabilities {
  readonly protocolVersions: readonly number[]
  readonly renderingReady: boolean
  readonly targetKinds: readonly string[]
  readonly shapes: readonly string[]
  readonly operations: readonly string[]
}

export interface FluidGlassRuntimeStatus {
  readonly renderer: Readonly<{
    state: string
    renderingReady: boolean
    lastError: FluidGlassError | null
  }>
}

export interface FluidGlassSession {
  readonly sessionId: string
  readonly token: string
  readonly generation: number
  readonly leaseMs: number
  readonly expiresAtMs: number
}

export interface FluidGlassMaterial {
  readonly glass_level: number
  readonly tint_enabled: boolean
  readonly tint_color: string
}

export interface FluidGlassLayerTarget {
  readonly id: string
  readonly kind: "layer"
  readonly selector: Readonly<{ namespace: string }>
  readonly material: Readonly<{
    source: "session"
    name: string
  }>
  readonly shape: Readonly<{
    kind: "rounded-rect"
    radius: number
  }>
  readonly enabled?: boolean
}

export interface FluidGlassReplacement {
  readonly generation: number
  readonly materials: Readonly<Record<string, FluidGlassMaterial>>
  readonly targets: readonly FluidGlassLayerTarget[]
}

export interface FluidGlassReadiness {
  readonly owner: string
  readonly generation: number
  readonly targetId: string
  readonly state: string
  readonly presentationStates: readonly string[]
}

export interface FluidGlassError {
  readonly code: string
  readonly path: string
  readonly message: string
}

export type FluidGlassResult<T> =
  | Readonly<{ ok: true; value: T }>
  | Readonly<{ ok: false; error: FluidGlassError }>

export interface FluidGlassProtocolClient {
  capabilities(signal?: CancellationSignal): Promise<FluidGlassResult<FluidGlassCapabilities>>
  runtimeStatus(signal?: CancellationSignal): Promise<FluidGlassResult<FluidGlassRuntimeStatus>>
  openSession(signal?: CancellationSignal): Promise<FluidGlassResult<FluidGlassSession>>
  replaceSession(
    session: FluidGlassSession,
    replacement: FluidGlassReplacement,
    signal?: CancellationSignal,
  ): Promise<FluidGlassResult<Readonly<{
    owner: string
    generation: number
    expiresAtMs: number
  }>>>
  heartbeat(
    session: FluidGlassSession,
    signal?: CancellationSignal,
  ): Promise<FluidGlassResult<Readonly<{
    sessionId: string
    generation: number
    leaseMs: number
    expiresAtMs: number
  }>>>
  inspectTarget(
    session: FluidGlassSession,
    targetId: string,
    signal?: CancellationSignal,
  ): Promise<FluidGlassResult<FluidGlassReadiness>>
  closeSession(
    session: FluidGlassSession,
    signal?: CancellationSignal,
  ): Promise<FluidGlassResult<Readonly<{ closed: boolean }>>>
}

export interface FluidGlassStatus {
  readonly configured: boolean
  readonly phase: FluidGlassPhase
  readonly desiredTargets: number
  readonly drawnTargets: number
  readonly activeGeneration: number | null
  readonly fallbackRequired: boolean
  readonly lastError: Readonly<{
    code: string
    message: string
  }> | null
}

export interface FluidGlassReadinessEvent {
  readonly owner: string
  readonly generation: number
  readonly targetId: string
  readonly state: string
  readonly presentation: Readonly<{
    output: string
    outputGeneration: number
    stage: string
  }>
}
