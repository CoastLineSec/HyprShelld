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
  readonly presentationHandoffs: Readonly<{
    retainUntilDrawn: boolean
    targetKinds: readonly string[]
    maximumTimeoutMs: number
    geometryMorph: Readonly<{
      layerTargets: boolean
      coordinateSpace: "surface-local"
      coordinateSpaces: readonly (
        "surface-local" | "output-local"
      )[]
      shapes: readonly string[]
      easings: readonly string[]
      anchor: "compositor-monotonic"
      reversal: boolean
      maximumDurationMs: number
    }> | null
  }> | null
  readonly visibilityTransitions: Readonly<{
    readonly layerTargets: boolean
    readonly translation: boolean
    readonly opacity: boolean
    readonly activation: "first-successful-draw"
    readonly anchor: "compositor-monotonic"
    readonly easings: readonly string[]
    readonly reversal: boolean
    readonly supersession: boolean
    readonly maximumDurationMs: number
  }> | null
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
  readonly handoffs?: readonly FluidGlassPresentationHandoffRequest[]
  readonly visibility_transitions?:
    readonly FluidGlassVisibilityTransitionRequest[]
}

export interface FluidGlassVisibilityTransitionRequest {
  readonly target_id: string
  readonly transition_id: string
  readonly source_generation: number
  readonly direction: "hide" | "reveal"
  readonly edge: "top" | "bottom" | "left" | "right"
  readonly source_rect: Readonly<{
    x: number
    y: number
    width: number
    height: number
  }>
  readonly source_radius: number
  readonly travel: number
  readonly duration_ms: number
  readonly easing: "ease-out-cubic"
  readonly anchor: "compositor-monotonic"
  readonly activation: "first-successful-draw"
  readonly timeout_ms: number
  readonly output: string
  readonly namespace: string
}

export interface FluidGlassVisibilityTransition {
  readonly targetId: string
  readonly transitionId: string
  readonly sourceGeneration: number
  readonly successorGeneration: number
  readonly direction: "hide" | "reveal"
  readonly state:
    | "armed"
    | "active"
    | "completed"
    | "failed"
    | "superseded"
  readonly anchorMs: number
  readonly durationMs: number
  readonly easing: "ease-out-cubic"
  readonly activation: "first-successful-draw"
  readonly startingProgress: number
  readonly sourceOffset: Readonly<{ x: number; y: number }>
  readonly destinationOffset: Readonly<{ x: number; y: number }>
  readonly sourceOpacity: number
  readonly destinationOpacity: number
  readonly output: string
  readonly outputGeneration: number | null
  readonly detail: string
}

export interface FluidGlassPresentationHandoffRequest {
  readonly target_id: string
  readonly source_generation: number
  readonly mode: "retain-until-drawn"
  readonly timeout_ms: number
  readonly morph?: Readonly<{
    transition_id: string
    duration_ms: number
    easing: "ease-out-cubic"
    anchor: "compositor-monotonic"
    coordinate_space?: "surface-local" | "output-local"
    source?: FluidGlassPresentationMorphEndpoint
    destination?: FluidGlassPresentationMorphEndpoint
  }>
}

export interface FluidGlassPresentationMorphEndpoint {
  readonly rect: Readonly<{
    x: number
    y: number
    width: number
    height: number
  }>
  readonly radius: number
}

export interface FluidGlassPresentationMorph {
  readonly transitionId: string
  readonly state: "active" | "settling" | "completed" | "failed"
  readonly coordinateSpace: "surface-local" | "output-local"
  readonly anchorMs: number
  readonly durationMs: number
  readonly easing: "ease-out-cubic"
  readonly source: FluidGlassPresentationMorphEndpoint
  readonly destination: FluidGlassPresentationMorphEndpoint
}

export interface FluidGlassPresentationHandoff {
  readonly targetId: string
  readonly sourceGeneration: number
  readonly successorGeneration: number
  readonly expiresAtMs: number
  readonly state: "retained" | "completed" | "failed"
  readonly morph: FluidGlassPresentationMorph | null
  readonly presentations: readonly Readonly<{
    output: string
    outputGeneration: number
    stage: string
    state: "retained" | "completed" | "failed"
  }>[]
}

export interface FluidGlassReadiness {
  readonly owner: string
  readonly generation: number
  readonly targetId: string
  readonly namespace: string
  readonly state: string
  // Why the plugin put the target in this state. Only "inactive" carries one
  // today, and it is the only thing that separates "not drawable yet" from
  // "not drawable at all".
  readonly detail: string | null
  readonly handoff: FluidGlassPresentationHandoff | null
  readonly visibilityTransition: FluidGlassVisibilityTransition | null
  readonly presentations: readonly Readonly<{
    output: string
    outputGeneration: number
    stage: string
    state: string
    sequence: number
  }>[]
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
    handoffs: readonly FluidGlassPresentationHandoff[]
    visibilityTransitions: readonly FluidGlassVisibilityTransition[]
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
  readonly transportActive: boolean
  readonly pluginAvailable: boolean
  readonly protocolCompatible: boolean
  readonly presentationHandoffSupported: boolean
  readonly presentationMorphSupported: boolean
  readonly presentationOutputLocalMorphSupported: boolean
  readonly visibilityTransitionSupported: boolean
  readonly rendererReady: boolean
  readonly eventConnection: "stopped" | "connecting" | "connected" | "disconnected"
  readonly phase: FluidGlassPhase
  readonly desiredTargets: number
  readonly resolvedTargets: number
  readonly drawnTargets: number
  readonly retainedTargets: number
  readonly inactiveTargets: number
  readonly neutralTargets: number
  readonly activeGeneration: number | null
  readonly fallbackRequired: boolean
  readonly lastSynchronization: string
  readonly maximumReadinessSequence: number
  readonly compositorInstance: string | null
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
