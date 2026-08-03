import type { CancellationSignal } from "../process/CommandRunner.ts"

export type FluidGlassPhase =
  | "disabled"
  | "plugin-unavailable"
  | "plugin-incompatible"
  | "renderer-not-ready"
  | "opening-session"
  | "session-active"
  | "publishing-generation"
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
  /** The plugin serves continuous per-output liveness rows in `status`. */
  readonly outputLiveness: boolean
  /** The plugin serves exact dynamic-target presentation rows in `status`. */
  readonly targetLiveness: boolean
}

export interface FluidGlassOutputLiveness {
  readonly name: string
  readonly generation: number
  readonly drawing: boolean
}

export interface FluidGlassTargetPresentationLiveness {
  readonly output: string
  readonly outputGeneration: number
  readonly state: string
  readonly drawing: boolean
}

export interface FluidGlassTargetLiveness {
  readonly owner: string
  readonly sessionGeneration: number
  readonly targetId: string
  readonly state: string
  readonly presentations: readonly FluidGlassTargetPresentationLiveness[]
}

export interface FluidGlassRuntimeStatus {
  readonly outputs: readonly FluidGlassOutputLiveness[]
  readonly targets: readonly FluidGlassTargetLiveness[]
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

/**
 * The v2 wire material. Field names are snake_case and every numeric value is
 * range-checked by the renderer, which rejects the whole material on any
 * violation rather than clamping.
 *
 * `blur_level` and `tint_level` are omitted (not null) when they should be
 * derived from `glass_level` — the renderer treats an absent optional as
 * "derive", and rejects an explicit null.
 */
export interface FluidGlassMaterial {
  readonly glass_level: number
  readonly blur_level?: number
  readonly tint_level?: number
  readonly light_mode: boolean
  readonly tint_enabled: boolean
  readonly tint_color: string
  readonly refraction: number
  readonly rim_band: number
  readonly bevel: number
  readonly rim_width: number
  readonly highlight: number
  readonly shadow: number
  readonly light_angle: number
  readonly specular: number
  readonly chroma: number
  readonly edge_depth: number
  readonly lens: number
  readonly lens_band: number
  readonly gloss: number
}

/**
 * Per-corner radii use the renderer's snake_case wire names.
 *
 * Only the compound form carries them; a uniform radius is expressed as a
 * `rounded-rect`, which the renderer draws without the compound refraction
 * clamp.
 */
export interface FluidGlassCornerRadii {
  readonly top_left: number
  readonly top_right: number
  readonly bottom_right: number
  readonly bottom_left: number
}

export type FluidGlassShape =
  | Readonly<{ kind: "rounded-rect"; radius: number }>
  | Readonly<{
      kind: "compound"
      base: Readonly<{ corner_radii: FluidGlassCornerRadii }>
    }>

export interface FluidGlassLayerTarget {
  readonly id: string
  readonly kind: "layer"
  readonly selector: Readonly<{ namespace: string }>
  readonly material: Readonly<{
    source: "session"
    name: string
  }>
  readonly shape: FluidGlassShape
  /**
   * An explicit sub-rectangle of the surface, surface-local.
   *
   * Absent means the compositor decides, which is now the normal case: it reads
   * the surface's live position and the client's own input region, so there is
   * one source of truth instead of two that can disagree.
   */
  readonly geometry?: Readonly<{
    space: "surface-local"
    x: number
    y: number
    width: number
    height: number
  }>
  readonly enabled?: boolean
}

export interface FluidGlassReplacement {
  readonly generation: number
  readonly materials: Readonly<Record<string, FluidGlassMaterial>>
  readonly targets: readonly FluidGlassLayerTarget[]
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
  closeSession(
    session: FluidGlassSession,
    signal?: CancellationSignal,
  ): Promise<FluidGlassResult<Readonly<{ closed: boolean }>>>
}

export interface FluidGlassStatus {
  readonly configured: boolean
  readonly transportActive: boolean
  readonly pluginAvailable: boolean
  readonly protocolCompatible: boolean
  /** Outputs whose liveness row currently reports drawing — the gate. */
  readonly drawingOutputs: readonly string[]
  /** Exact target ids whose current presentation is confirmed drawn. */
  readonly drawingTargets: readonly string[]
  /** Whether exact target rows, rather than the compatibility fallback, are active. */
  readonly targetLiveness: boolean
  readonly rendererReady: boolean
  readonly eventConnection: "stopped" | "connecting" | "connected" | "disconnected"
  readonly phase: FluidGlassPhase
  readonly desiredTargets: number
  readonly activeGeneration: number | null
  readonly lastSynchronization: string
  readonly compositorInstance: string | null
  readonly lastError: Readonly<{
    code: string
    message: string
  }> | null
}
