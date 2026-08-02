import { DEFAULT_CONFIG } from "../../config/defaults.ts"
import type { FluidGlassMaterialConfig } from "../../config/types.ts"
import type { DiagnosticService } from "../../diagnostics/DiagnosticService.ts"
import { CancellationController } from "../process/CommandRunner.ts"
import { buildWireMaterial, materialsEqual } from "./material.ts"
import type {
  HyprlandEventMonitor,
  HyprlandEventMonitorListener,
} from "../hyprland/HyprlandEventMonitor.ts"
import type { FluidGlassClock, FluidGlassScheduler, ScheduledTask } from "./scheduler.ts"
import type {
  FluidGlassLayerTarget,
  FluidGlassMaterial,
  FluidGlassPhase,
  FluidGlassPresentationHandoffRequest,
  FluidGlassPresentationMorph,
  FluidGlassProtocolClient,
  FluidGlassSession,
  FluidGlassStatus,
  FluidGlassVisibilityTransition,
} from "./types.ts"

const REQUIRED_OPERATIONS = [
  "capabilities",
  "status",
  "session.open",
  "session.replace",
  "session.heartbeat",
  "session.close",
  "target.inspect",
]

export interface FluidGlassStartOptions {
  readonly enabled: boolean
  readonly material: FluidGlassMaterialConfig
  readonly compositorInstance: string
}

export interface FluidGlassRetryPolicy {
  readonly maximumAttempts: number
  readonly baseDelayMs: number
  readonly unavailableDelayMs?: number
}

export interface FluidGlassTargetUpdateOptions {
  readonly handoffTargetIds?: readonly string[]
  readonly morphs?: readonly FluidGlassTargetMorphRequest[]
  readonly visibilityTransitions?:
    readonly FluidGlassTargetVisibilityRequest[]
}

export interface FluidGlassTargetVisibilityRequest {
  readonly targetId: string
  readonly transitionId: string
  readonly direction: "hide" | "reveal"
  readonly edge: "top" | "bottom" | "left" | "right"
  readonly sourceRect: Readonly<{
    x: number
    y: number
    width: number
    height: number
  }>
  readonly sourceRadius: number
  readonly travel: number
  readonly durationMs: number
  readonly easing: "ease-out-cubic"
  readonly output: string
  readonly namespace: string
}

export interface FluidGlassTargetMorphRequest {
  readonly targetId: string
  readonly transitionId: string
  readonly durationMs: number
  readonly easing: "ease-out-cubic"
  readonly coordinateSpace?: "surface-local" | "output-local"
  readonly source?: FluidGlassPresentationMorph["source"]
  readonly destination?: FluidGlassPresentationMorph["destination"]
}

export interface FluidGlassTargetUpdateResult {
  readonly acceptedHandoffTargetIds: readonly string[]
  readonly acceptedMorphs: readonly FluidGlassPresentationMorph[]
  readonly acceptedVisibilityTransitions:
    readonly FluidGlassVisibilityTransition[]
}

const NO_ACCEPTED_HANDOFFS: FluidGlassTargetUpdateResult = Object.freeze({
  acceptedHandoffTargetIds: Object.freeze([]),
  acceptedMorphs: Object.freeze([]),
  acceptedVisibilityTransitions: Object.freeze([]),
})

const PRESENTATION_HANDOFF_TIMEOUT_MS = 750

// A reveal has to create a layer surface, let the compositor map it, and reach a
// first successful draw before the transition can activate. The handoff budget is
// far too short for that, so visibility transitions get their own. The plugin caps
// this at its advertised presentation-handoff limit.
const VISIBILITY_TRANSITION_TIMEOUT_MS = 1_500

const DEFAULT_RETRY: FluidGlassRetryPolicy = Object.freeze({
  maximumAttempts: 3,
  baseDelayMs: 250,
  unavailableDelayMs: 5_000,
})

function rejectedHandoffIndex(path: string): number | null {
  const match = /^handoffs\[(\d+)\](?:\.|$)/.exec(path)
  if (!match) return null
  const index = Number.parseInt(match[1], 10)
  return Number.isSafeInteger(index) ? index : null
}

export class FluidGlassService {
  private readonly client: FluidGlassProtocolClient
  private readonly diagnostics: DiagnosticService
  private readonly scheduler: FluidGlassScheduler
  private readonly clock: FluidGlassClock
  private readonly retryPolicy: FluidGlassRetryPolicy
  private readonly eventMonitor: HyprlandEventMonitor
  private configured = false
  private transportActive = false
  private pluginAvailable = false
  private protocolCompatible = false
  private presentationHandoffSupported = false
  private presentationMorphSupported = false
  private presentationOutputLocalMorphSupported = false
  private visibilityTransitionSupported = false
  private visibilityTransitionMaximumDurationMs = 0
  private visibilityTransitionTimeoutMs = 0
  private presentationHandoffTimeoutMs = 0
  private rendererReady = false
  private running = false
  private phase: FluidGlassPhase = "closed"
  private material: FluidGlassMaterial = buildWireMaterial(
    DEFAULT_CONFIG.fluidGlass.material,
  )
  private desired = new Map<string, FluidGlassLayerTarget>()
  private desiredRevision = 0
  private publishedRevision = -1
  private resolved = new Set<string>()
  private drawn = new Set<string>()
  // Target id -> the plugin's reason it will not be drawn as published.
  private inactive = new Map<string, string>()
  private continuing = new Set<string>()
  private retained = new Set<string>()
  private requestedHandoffs = new Set<string>()
  private requestedHandoffRevision = -1
  private requestedHandoffSourceGeneration: number | null = null
  private acceptedHandoffRevision = -1
  private acceptedHandoffs = new Set<string>()
  private requestedMorphs =
    new Map<string, FluidGlassTargetMorphRequest>()
  private acceptedMorphs: readonly FluidGlassPresentationMorph[] =
    Object.freeze([])
  private requestedVisibilityTransitions =
    new Map<string, FluidGlassTargetVisibilityRequest>()
  private requestedVisibilityRevision = -1
  private acceptedVisibilityTransitions:
    readonly FluidGlassVisibilityTransition[] = Object.freeze([])
  private session: FluidGlassSession | null = null
  private owner: string | null = null
  private operationEpoch = 0
  private operationCancellation: CancellationController | null = null
  private publishPromise: Promise<void> | null = null
  private heartbeatTask: ScheduledTask | null = null
  private leaseTask: ScheduledTask | null = null
  private retryTask: ScheduledTask | null = null
  private inspectionTask: ScheduledTask | null = null
  private inspectionPromise: Promise<void> | null = null
  private inspectionRequested = false
  private inspectionAttempts = 0
  private retryAttempts = 0
  private eventConnection: FluidGlassStatus["eventConnection"] = "stopped"
  private compositorInstance: string | null = null
  private lastSynchronization = "not-started"
  private maximumReadinessSequence = 0
  private stopEventSubscription: (() => void) | null = null
  private readonly statusListeners = new Set<(status: FluidGlassStatus) => void>()
  private lastError: { code: string; message: string } | null = null

  constructor(
    client: FluidGlassProtocolClient,
    diagnostics: DiagnosticService,
    scheduler: FluidGlassScheduler,
    clock: FluidGlassClock,
    eventMonitor: HyprlandEventMonitor,
    retryPolicy: FluidGlassRetryPolicy = DEFAULT_RETRY,
  ) {
    this.client = client
    this.diagnostics = diagnostics
    this.scheduler = scheduler
    this.clock = clock
    this.eventMonitor = eventMonitor
    this.retryPolicy = retryPolicy
  }

  get status(): FluidGlassStatus {
    return Object.freeze({
      configured: this.configured,
      transportActive: this.transportActive,
      pluginAvailable: this.pluginAvailable,
      protocolCompatible: this.protocolCompatible,
      presentationHandoffSupported: this.presentationHandoffSupported,
      presentationMorphSupported: this.presentationMorphSupported,
      presentationOutputLocalMorphSupported:
        this.presentationOutputLocalMorphSupported,
      visibilityTransitionSupported:
        this.visibilityTransitionSupported,
      rendererReady: this.rendererReady,
      eventConnection: this.eventConnection,
      phase: this.phase,
      desiredTargets: this.desired.size,
      resolvedTargets: this.resolved.size,
      drawnTargets: this.drawn.size,
      retainedTargets: this.retained.size,
      inactiveTargets: this.inactive.size,
      neutralTargets: Math.max(
        0,
        this.desired.size -
          new Set([...this.drawn, ...this.continuing]).size,
      ),
      activeGeneration: this.session?.generation ?? null,
      fallbackRequired:
        this.desired.size > 0 &&
        new Set([...this.drawn, ...this.continuing]).size !== this.desired.size,
      lastSynchronization: this.lastSynchronization,
      maximumReadinessSequence: this.maximumReadinessSequence,
      compositorInstance: this.compositorInstance,
      lastError: this.lastError ? Object.freeze({ ...this.lastError }) : null,
    })
  }

  subscribeStatus(listener: (status: FluidGlassStatus) => void): () => void {
    this.statusListeners.add(listener)
    listener(this.status)
    return () => this.statusListeners.delete(listener)
  }

  isTargetDrawn(targetId: string): boolean {
    return this.drawn.has(targetId)
  }

  isTargetPresented(targetId: string): boolean {
    return this.drawn.has(targetId) || this.continuing.has(targetId)
  }

  async start(options: FluidGlassStartOptions): Promise<void> {
    this.cancelAll()
    this.running = true
    this.configured = options.enabled
    this.transportActive = options.enabled
    this.compositorInstance = options.compositorInstance
    this.material = buildWireMaterial(options.material)
    this.lastError = null
    this.pluginAvailable = false
    this.protocolCompatible = false
    this.presentationHandoffSupported = false
    this.presentationMorphSupported = false
    this.presentationOutputLocalMorphSupported = false
    this.visibilityTransitionSupported = false
    this.visibilityTransitionMaximumDurationMs = 0
    this.visibilityTransitionTimeoutMs = 0
    this.presentationHandoffTimeoutMs = 0
    this.rendererReady = false
    this.eventConnection = "stopped"
    this.lastSynchronization = options.enabled ? "starting" : "disabled"
    this.maximumReadinessSequence = 0
    this.retryAttempts = 0
    this.invalidateSession()

    if (!options.enabled) {
      this.setPhase("disabled")
      return
    }
    this.stopEventSubscription = this.eventMonitor.subscribe((event) =>
      this.onEventNotification(event),
    )
    await this.connectNow()
  }

  async setDesiredTargets(
    targets: readonly FluidGlassLayerTarget[],
    options: FluidGlassTargetUpdateOptions = {},
  ): Promise<FluidGlassTargetUpdateResult> {
    if (!this.running || this.phase === "closing" || this.phase === "closed") {
      return NO_ACCEPTED_HANDOFFS
    }
    const next = new Map<string, FluidGlassLayerTarget>()
    const namespaces = new Set<string>()
    const sortedTargets = [...targets].sort((left, right) =>
      left.id.localeCompare(right.id),
    )
    for (const target of sortedTargets) {
      if (next.has(target.id)) {
        throw new Error("Duplicate Fluid Glass target id: " + target.id)
      }
      if (namespaces.has(target.selector.namespace)) {
        throw new Error(
          "Duplicate Fluid Glass layer namespace: " + target.selector.namespace,
        )
      }
      namespaces.add(target.selector.namespace)
      next.set(
        target.id,
        Object.freeze({
          ...target,
          selector: Object.freeze({ ...target.selector }),
          material: Object.freeze({ ...target.material }),
          shape: Object.freeze({ ...target.shape }),
          // An absent geometry must stay absent rather than becoming an empty
          // object: the compositor reads "no rect" as "use the surface", and an
          // empty rect would be a zero-sized one.
          ...(target.geometry
            ? { geometry: Object.freeze({ ...target.geometry }) }
            : {}),
        }),
      )
    }
    if (
      this.targetsEqual(next) &&
      (
        (options.visibilityTransitions?.length ?? 0) === 0 ||
        !this.visibilityTransitionSupported
      )
    ) {
      if (this.publishPromise) {
        await this.publishPromise
      }
      return NO_ACCEPTED_HANDOFFS
    }
    const handoffCandidates = new Set<string>()
    const morphCandidates =
      new Map<string, FluidGlassTargetMorphRequest>()
    const visibilityCandidates =
      new Map<string, FluidGlassTargetVisibilityRequest>()
    if (
      this.presentationHandoffSupported &&
      this.session &&
      this.presentationHandoffTimeoutMs > 0
    ) {
      for (const targetId of options.handoffTargetIds ?? []) {
        const previous = this.desired.get(targetId)
        const successor = next.get(targetId)
        if (
          previous &&
          successor &&
          previous.selector.namespace === successor.selector.namespace &&
          this.isTargetPresented(targetId)
        ) {
          handoffCandidates.add(targetId)
        }
      }
      for (const [targetId, successor] of next) {
        const previous = this.desired.get(targetId)
        if (
          previous &&
          JSON.stringify(previous) === JSON.stringify(successor) &&
          this.isTargetPresented(targetId)
        ) {
          handoffCandidates.add(targetId)
        }
      }
      if (this.presentationMorphSupported) {
        for (const morph of options.morphs ?? []) {
          if (
            handoffCandidates.has(morph.targetId) &&
            morph.durationMs > 0 &&
            (
              morph.coordinateSpace !== "output-local" ||
              this.presentationOutputLocalMorphSupported
            )
          ) {
            morphCandidates.set(
              morph.targetId,
              Object.freeze({
                ...morph,
                ...(morph.source
                  ? {
                      source: Object.freeze({
                        rect: Object.freeze({ ...morph.source.rect }),
                        radius: morph.source.radius,
                      }),
                    }
                  : {}),
                ...(morph.destination
                  ? {
                      destination: Object.freeze({
                        rect: Object.freeze({
                          ...morph.destination.rect,
                        }),
                        radius: morph.destination.radius,
                      }),
                    }
                  : {}),
              }),
            )
          }
        }
      }
    }
    if (
      this.visibilityTransitionSupported &&
      this.session &&
      this.visibilityTransitionMaximumDurationMs > 0 &&
      this.visibilityTransitionTimeoutMs > 0
    ) {
      for (const transition of options.visibilityTransitions ?? []) {
        const successor = next.get(transition.targetId)
        if (
          successor &&
          successor.selector.namespace === transition.namespace &&
          transition.durationMs > 0
        ) {
          visibilityCandidates.set(
            transition.targetId,
            Object.freeze({
              ...transition,
              sourceRect: Object.freeze({ ...transition.sourceRect }),
            }),
          )
        }
      }
    }
    this.desired = next
    this.desiredRevision += 1
    const requestedRevision = this.desiredRevision
    this.requestedHandoffs = handoffCandidates
    this.requestedMorphs = morphCandidates
    this.requestedHandoffRevision = handoffCandidates.size > 0
      ? this.desiredRevision
      : -1
    this.requestedHandoffSourceGeneration = handoffCandidates.size > 0
      ? this.session?.generation ?? null
      : null
    this.acceptedHandoffRevision = -1
    this.acceptedHandoffs.clear()
    this.acceptedMorphs = Object.freeze([])
    this.requestedVisibilityTransitions = visibilityCandidates
    this.requestedVisibilityRevision = visibilityCandidates.size > 0
      ? this.desiredRevision
      : -1
    this.acceptedVisibilityTransitions = Object.freeze([])
    this.maximumReadinessSequence = 0
    this.resolved.clear()
    this.drawn.clear()
    this.inactive.clear()
    this.continuing = new Set(handoffCandidates)
    this.retained.clear()
    this.emitStatus()
    if (this.session && this.transportActive) {
      await this.reconcile()
    }
    if (
      this.publishedRevision !== requestedRevision ||
      this.acceptedHandoffRevision !== requestedRevision
    ) {
      return NO_ACCEPTED_HANDOFFS
    }
    let acceptedVisibility = this.acceptedVisibilityTransitions
    if (acceptedVisibility.some(({ state }) => state === "armed")) {
      acceptedVisibility = Object.freeze(
        (await Promise.all(
          acceptedVisibility.map((transition) =>
            this.waitForVisibilityActivation(transition)
          ),
        )).filter(
          (transition): transition is FluidGlassVisibilityTransition =>
            transition !== null,
        ),
      )
      this.acceptedVisibilityTransitions = acceptedVisibility
    }
    return Object.freeze({
      acceptedHandoffTargetIds: Object.freeze(
        [...this.acceptedHandoffs].sort((left, right) =>
          left.localeCompare(right)
        ),
      ),
      acceptedMorphs: this.acceptedMorphs,
      acceptedVisibilityTransitions: acceptedVisibility,
    })
  }

  /**
   * Applies a new material without restarting the shell.
   *
   * The material rides on the session replacement alongside the targets, so a
   * material-only change still needs a fresh generation. Readiness is dropped
   * with it: material reload is not an attachment transition, so the surface
   * returns to the neutral GTK material until the compositor confirms it drew
   * the new generation.
   */
  async setMaterial(config: FluidGlassMaterialConfig): Promise<void> {
    if (!this.running || this.phase === "closing" || this.phase === "closed") {
      return
    }
    const next = buildWireMaterial(config)
    if (materialsEqual(this.material, next)) {
      if (this.publishPromise) {
        await this.publishPromise
      }
      return
    }
    this.material = next
    this.desiredRevision += 1
    this.maximumReadinessSequence = 0
    this.resolved.clear()
    this.drawn.clear()
    this.inactive.clear()
    this.clearHandoffState()
    this.emitStatus()
    if (this.session && this.transportActive) {
      await this.reconcile()
    }
  }

  async setEnabled(enabled: boolean): Promise<void> {
    if (!this.running || this.phase === "closing" || this.phase === "closed") {
      return
    }
    if (enabled === this.configured) {
      if (this.publishPromise) await this.publishPromise
      return
    }

    if (!enabled) {
      const session = this.session
      this.configured = false
      this.transportActive = false
      this.cancelAll()
      this.stopEventSubscription?.()
      this.stopEventSubscription = null
      this.eventConnection = "stopped"
      this.desired = new Map()
      this.desiredRevision += 1
      this.pluginAvailable = false
      this.protocolCompatible = false
      this.presentationHandoffSupported = false
      this.presentationMorphSupported = false
      this.presentationOutputLocalMorphSupported = false
      this.visibilityTransitionSupported = false
      this.visibilityTransitionMaximumDurationMs = 0
    this.visibilityTransitionTimeoutMs = 0
      this.presentationHandoffTimeoutMs = 0
      this.rendererReady = false
      this.retryAttempts = 0
      this.invalidateSession()
      this.lastError = null
      this.lastSynchronization = "disabled"
      this.setPhase("disabled")
      if (session) {
        const cancellation = new CancellationController()
        try {
          await this.client.closeSession(session, cancellation.signal)
        } catch {
          // Lease expiry safely releases a session that cannot be closed.
        }
      }
      return
    }

    this.configured = true
    this.transportActive = true
    this.pluginAvailable = false
    this.protocolCompatible = false
    this.presentationHandoffSupported = false
    this.presentationMorphSupported = false
    this.presentationOutputLocalMorphSupported = false
    this.visibilityTransitionSupported = false
    this.visibilityTransitionMaximumDurationMs = 0
    this.visibilityTransitionTimeoutMs = 0
    this.presentationHandoffTimeoutMs = 0
    this.rendererReady = false
    this.retryAttempts = 0
    this.lastError = null
    this.lastSynchronization = "starting"
    this.stopEventSubscription = this.eventMonitor.subscribe((event) =>
      this.onEventNotification(event),
    )
    await this.connectNow()
  }

  async connectNow(): Promise<void> {
    if (!this.running || !this.configured || !this.transportActive) {
      return
    }
    this.cancelSessionTimers()
    const epoch = ++this.operationEpoch
    const cancellation = this.newOperation()
    this.setPhase(this.retryAttempts > 0 ? "reconnecting" : "opening-session")

    const capabilities = await this.client.capabilities(cancellation.signal)
    if (!this.isCurrent(epoch, cancellation)) return
    if (!capabilities.ok) {
      this.connectionFailed(capabilities.error.code, capabilities.error.message)
      return
    }
    this.pluginAvailable = true
    const compatible =
      capabilities.value.protocolVersions.includes(2) &&
      capabilities.value.targetKinds.includes("layer") &&
      capabilities.value.shapes.includes("rounded-rect") &&
      REQUIRED_OPERATIONS.every((operation) =>
        capabilities.value.operations.includes(operation),
      )
    if (!compatible) {
      this.protocolCompatible = false
      this.fail(
        "plugin-incompatible",
        "unsupported-capabilities",
        "HyprFluidGlass does not provide the required v2 layer-target contract",
      )
      return
    }
    this.protocolCompatible = true
    const handoffCapability = capabilities.value.presentationHandoffs
    this.presentationHandoffSupported =
      handoffCapability?.retainUntilDrawn === true &&
      handoffCapability.targetKinds.includes("layer") &&
      handoffCapability.maximumTimeoutMs > 0
    this.presentationHandoffTimeoutMs = this.presentationHandoffSupported
      ? Math.min(
          PRESENTATION_HANDOFF_TIMEOUT_MS,
          handoffCapability?.maximumTimeoutMs ?? 0,
        )
      : 0
    const morphCapability = handoffCapability?.geometryMorph
    this.presentationMorphSupported =
      this.presentationHandoffSupported &&
      morphCapability?.layerTargets === true &&
      morphCapability.coordinateSpace === "surface-local" &&
      morphCapability.shapes.includes("rounded-rect-uniform-radius") &&
      morphCapability.easings.includes("ease-out-cubic") &&
      morphCapability.anchor === "compositor-monotonic" &&
      morphCapability.reversal &&
      morphCapability.maximumDurationMs > 0
    const morphCoordinateSpaces: readonly string[] =
      morphCapability?.coordinateSpaces ??
        (morphCapability ? [morphCapability.coordinateSpace] : [])
    this.presentationOutputLocalMorphSupported =
      this.presentationMorphSupported &&
      morphCoordinateSpaces.includes("output-local")
    const visibilityCapability =
      capabilities.value.visibilityTransitions
    this.visibilityTransitionSupported =
      visibilityCapability?.layerTargets === true &&
      visibilityCapability.translation &&
      visibilityCapability.opacity &&
      visibilityCapability.activation ===
        "first-successful-draw" &&
      visibilityCapability.anchor === "compositor-monotonic" &&
      visibilityCapability.easings.includes("ease-out-cubic") &&
      visibilityCapability.reversal &&
      visibilityCapability.supersession &&
      visibilityCapability.maximumDurationMs > 0
    this.visibilityTransitionMaximumDurationMs =
      this.visibilityTransitionSupported
        ? visibilityCapability?.maximumDurationMs ?? 0
        : 0
    // The plugin validates a visibility transition's timeout against the same
    // limit it advertises for presentation handoffs, not against the transition
    // duration limit.
    this.visibilityTransitionTimeoutMs =
      this.visibilityTransitionSupported
        ? Math.min(
            VISIBILITY_TRANSITION_TIMEOUT_MS,
            handoffCapability?.maximumTimeoutMs ??
              VISIBILITY_TRANSITION_TIMEOUT_MS,
          )
        : 0
    if (!capabilities.value.renderingReady) {
      this.rendererReady = false
      const status = await this.client.runtimeStatus(cancellation.signal)
      if (!this.isCurrent(epoch, cancellation)) return
      const rendererError = status.ok ? status.value.renderer.lastError : null
      this.fail(
        "renderer-not-ready",
        rendererError?.code ?? "renderer-not-ready",
        rendererError?.message ??
          "HyprFluidGlass reported that its renderer is not ready",
      )
      this.scheduleReconnect()
      return
    }
    this.rendererReady = true

    const opened = await this.client.openSession(cancellation.signal)
    if (!this.isCurrent(epoch, cancellation)) return
    if (!opened.ok) {
      this.connectionFailed(opened.error.code, opened.error.message)
      return
    }
    this.session = opened.value
    this.owner = null
    this.publishedRevision = -1
    this.retryAttempts = 0
    this.lastError = null
    this.lastSynchronization = "session-opened"
    this.setPhase("session-active")
    this.scheduleSessionTimers()
    await this.reconcile()
  }

  async refreshReadiness(): Promise<void> {
    const session = this.session
    if (!session || !this.running) return
    const epoch = this.operationEpoch
    const generation = session.generation
    const cancellation = this.newOperation(false)
    const runtimeStatus = await this.client.runtimeStatus(cancellation.signal)
    if (!this.isCurrent(epoch, cancellation) || this.session?.generation !== generation) {
      return
    }
    if (!runtimeStatus.ok) {
      this.lastSynchronization = "runtime-status-failed"
      this.sessionFailed(runtimeStatus.error.code, runtimeStatus.error.message)
      return
    }
    this.pluginAvailable = true
    this.rendererReady = runtimeStatus.value.renderer.renderingReady
    if (!this.rendererReady) {
      this.lastSynchronization = "renderer-not-ready"
      this.sessionFailed(
        runtimeStatus.value.renderer.lastError?.code ?? "renderer-not-ready",
        runtimeStatus.value.renderer.lastError?.message ??
          "HyprFluidGlass renderer readiness could not be confirmed",
      )
      return
    }
    if (this.desired.size === 0) {
      this.resolved.clear()
      this.drawn.clear()
      this.inactive.clear()
      this.clearHandoffState()
      this.lastError = null
      this.lastSynchronization = "no-targets"
      this.setPhase("session-active")
      this.emitStatus()
      return
    }
    const resolved = new Set<string>()
    const drawn = new Set<string>()
    const retained = new Set<string>()
    const inactive = new Map<string, string>()
    let awaitingResolution = false
    let terminalFailure = false
    let inspectionError: { code: string; message: string } | null = null

    for (const [targetId, target] of this.desired) {
      const inspected = await this.client.inspectTarget(session, targetId, cancellation.signal)
      if (!this.isCurrent(epoch, cancellation) || this.session?.generation !== generation) {
        return
      }
      if (!inspected.ok) {
        if (this.isLostSessionError(inspected.error.code)) {
          this.sessionFailed(inspected.error.code, inspected.error.message)
          return
        }
        inspectionError = {
          code: inspected.error.code,
          message: inspected.error.message,
        }
        continue
      }
      const readiness = inspected.value
      const identityMatches =
        readiness.generation === generation &&
        readiness.owner === this.owner &&
        readiness.targetId === targetId &&
        readiness.namespace === target.selector.namespace
      if (!identityMatches) {
        inspectionError = {
          code: "stale-inspection",
          message: "HyprFluidGlass inspection did not match the current target identity",
        }
        continue
      }
      if (readiness.presentations.length > 0) {
        resolved.add(targetId)
        this.maximumReadinessSequence = Math.max(
          this.maximumReadinessSequence,
          ...readiness.presentations.map(({ sequence }) => sequence),
        )
      }
      if (
        readiness.presentations.length > 0 &&
        readiness.presentations.every((presentation) => presentation.state === "drawn")
      ) {
        drawn.add(targetId)
      } else if (readiness.state === "inactive") {
        // The plugin resolved the target and will never draw it as published —
        // it is disabled, clipped to nothing, off every output, or outranked.
        // Waiting is pointless; only a new publish can change it.
        inactive.set(
          targetId,
          readiness.detail ?? "target is inactive",
        )
      } else if (
        readiness.presentations.length === 0 &&
        (readiness.state === "accepted" || readiness.state === "unresolved")
      ) {
        awaitingResolution = true
      } else if (
        ["invalid", "unsupported", "capture-failed", "shader-failed", "resource-limited", "expired", "detached"]
          .includes(readiness.state) ||
        readiness.presentations.some((presentation) =>
          ["invalid", "unsupported", "capture-failed", "shader-failed", "resource-limited", "expired", "detached"]
            .includes(presentation.state),
        )
      ) {
        terminalFailure = true
      }
      const handoff = readiness.handoff
      if (
        handoff?.state === "retained" &&
        handoff.targetId === targetId &&
        handoff.successorGeneration === generation &&
        handoff.sourceGeneration < generation &&
        handoff.presentations.length > 0 &&
        handoff.presentations.every(
          (presentation) => presentation.state === "retained",
        )
      ) {
        retained.add(targetId)
      }
    }
    this.resolved = resolved
    this.drawn = drawn
    this.retained = retained
    this.continuing = new Set(retained)
    this.inactive = inactive
    this.lastError = terminalFailure
      ? {
          code: "terminal-target-failure",
          message: "HyprFluidGlass reported a terminal target presentation failure",
        }
      : inspectionError
    // Inactivity outranks awaiting-resolution: a target the plugin will not
    // draw is the fact worth reporting, and reading it as "still resolving"
    // is exactly the mistake that made this state invisible.
    this.lastSynchronization =
      drawn.size === this.desired.size
        ? "drawn"
        : terminalFailure
          ? "terminal-target-failure"
          : inactive.size > 0
            ? "targets-inactive"
            : awaitingResolution
              ? "awaiting-resolution"
              : "awaiting-draw"
    this.setPhase(
      drawn.size === this.desired.size
        ? "target-drawn"
        : awaitingResolution
          ? "awaiting-target-resolution"
          : "awaiting-draw-acknowledgement",
    )
    this.emitStatus()
    // An inactive target still gets polled: only the plugin knows when the
    // panel lands back on an output, and nothing else would ever revisit it.
    if (drawn.size !== this.desired.size && !terminalFailure) {
      this.scheduleInspection()
    } else {
      this.inspectionAttempts = 0
    }
  }

  async heartbeatNow(): Promise<void> {
    const session = this.session
    if (!session || !this.running) return
    const epoch = this.operationEpoch
    const cancellation = this.newOperation(false)
    const result = await this.client.heartbeat(session, cancellation.signal)
    if (!this.isCurrent(epoch, cancellation) || !this.sessionMatches(session)) return
    if (!result.ok) {
      this.sessionFailed(result.error.code, result.error.message)
      return
    }
    if (
      result.value.sessionId !== session.sessionId ||
      result.value.generation !== session.generation
    ) {
      this.sessionFailed(
        "stale-generation",
        "Heartbeat returned a different session or generation",
      )
      return
    }
    const current = this.session
    if (!current || !this.sessionMatches(session)) return
    this.session = Object.freeze({
      ...current,
      leaseMs: result.value.leaseMs,
      expiresAtMs: result.value.expiresAtMs,
    })
    this.scheduleSessionTimers()
  }

  notifyPluginReload(): void {
    if (!this.running || !this.configured || !this.transportActive) return
    this.invalidateSession()
    this.pluginAvailable = false
    this.protocolCompatible = false
    this.presentationHandoffSupported = false
    this.presentationMorphSupported = false
    this.presentationOutputLocalMorphSupported = false
    this.visibilityTransitionSupported = false
    this.visibilityTransitionMaximumDurationMs = 0
    this.visibilityTransitionTimeoutMs = 0
    this.presentationHandoffTimeoutMs = 0
    this.rendererReady = false
    this.resolved.clear()
    this.drawn.clear()
    this.inactive.clear()
    this.clearHandoffState()
    this.lastSynchronization = "plugin-reload"
    this.lastError = {
      code: "plugin-reload",
      message: "HyprFluidGlass reloaded; a fresh session is required",
    }
    this.setPhase("reconnecting")
    this.scheduleReconnect(0)
  }

  async stop(): Promise<void> {
    if (this.phase === "closed") return
    this.running = false
    this.transportActive = false
    this.setPhase("closing")
    const session = this.session
    this.cancelAll()
    this.stopEventSubscription?.()
    this.stopEventSubscription = null
    this.eventConnection = "stopped"
    this.resolved.clear()
    this.drawn.clear()
    this.inactive.clear()
    this.clearHandoffState()
    this.session = null
    this.owner = null
    if (session) {
      const closeCancellation = new CancellationController()
      try {
        await this.client.closeSession(session, closeCancellation.signal)
      } catch {
        // Lease expiry safely abandons a close that cannot be delivered.
      }
    }
    this.setPhase("closed")
  }

  private reconcile(): Promise<void> {
    if (this.publishPromise) return this.publishPromise
    const publishing = this.publishLoop()
    this.publishPromise = publishing
    const finished = (): void => {
      if (this.publishPromise !== publishing) return
      this.publishPromise = null
      if (
        this.running &&
        this.session &&
        this.publishedRevision !== this.desiredRevision
      ) {
        void this.reconcile()
      }
    }
    void publishing.then(finished, finished)
    return publishing
  }

  private async publishLoop(): Promise<void> {
    while (
      this.running &&
      this.session &&
      this.publishedRevision !== this.desiredRevision
    ) {
      const session = this.session
      const epoch = this.operationEpoch
      const revision = this.desiredRevision
      const generation = session.generation + 1
      const cancellation = this.newOperation(false)
      const targets = [...this.desired.values()]
      const requestedHandoffIds =
        this.requestedHandoffRevision === revision
          ? [...this.requestedHandoffs].filter((targetId) =>
              this.desired.has(targetId),
            )
          : []
      const requestedMorphs = new Map(this.requestedMorphs)
      const requestedVisibility =
        this.requestedVisibilityRevision === revision
          ? new Map(this.requestedVisibilityTransitions)
          : new Map<string, FluidGlassTargetVisibilityRequest>()
      let activeHandoffIds = [...requestedHandoffIds]
      const wireHandoffs = (
        targetIds: readonly string[],
      ): FluidGlassPresentationHandoffRequest[] =>
        targetIds.map((targetId) => Object.freeze({
            target_id: targetId,
            source_generation: session.generation,
            mode: "retain-until-drawn" as const,
            timeout_ms: this.presentationHandoffTimeoutMs,
            ...(requestedMorphs.get(targetId)
              ? {
                  morph: {
                    transition_id:
                      requestedMorphs.get(targetId)!.transitionId,
                    duration_ms: Math.min(
                      requestedMorphs.get(targetId)!.durationMs,
                      this.presentationHandoffTimeoutMs,
                    ),
                    easing: "ease-out-cubic" as const,
                    anchor: "compositor-monotonic" as const,
                    ...(requestedMorphs.get(targetId)!.coordinateSpace
                      ? {
                          coordinate_space:
                            requestedMorphs.get(targetId)!.coordinateSpace,
                        }
                      : {}),
                    ...(requestedMorphs.get(targetId)!.source
                      ? {
                          source: requestedMorphs.get(targetId)!.source,
                        }
                      : {}),
                    ...(requestedMorphs.get(targetId)!.destination
                      ? {
                          destination:
                            requestedMorphs.get(targetId)!.destination,
                        }
                      : {}),
                  },
                }
              : {}),
          }))
      let handoffs = activeHandoffIds.length > 0
        ? wireHandoffs(activeHandoffIds)
        : undefined
      let visibilityTransitions = requestedVisibility.size > 0
        ? [...requestedVisibility.values()].map((transition) =>
            Object.freeze({
              target_id: transition.targetId,
              transition_id: transition.transitionId,
              source_generation: session.generation,
              direction: transition.direction,
              edge: transition.edge,
              source_rect: transition.sourceRect,
              source_radius: transition.sourceRadius,
              travel: transition.travel,
              duration_ms: Math.min(
                transition.durationMs,
                this.visibilityTransitionMaximumDurationMs,
              ),
              easing: "ease-out-cubic" as const,
              anchor: "compositor-monotonic" as const,
              activation: "first-successful-draw" as const,
              timeout_ms: this.visibilityTransitionTimeoutMs,
              output: transition.output,
              namespace: transition.namespace,
            })
          )
        : undefined
      this.drawn.clear()
      // A new generation reassesses every target, so last generation's
      // inactivity says nothing about this one.
      this.inactive.clear()
      this.setPhase("publishing-generation")
      const replace = () => this.client.replaceSession(
        session, {
          generation,
          materials: { bar: this.material },
          targets,
          ...(handoffs ? { handoffs } : {}),
          ...(visibilityTransitions
            ? { visibility_transitions: visibilityTransitions }
            : {}),
        },
        cancellation.signal,
      )
      let result = await replace()
      if (!this.isCurrent(epoch, cancellation) || !this.sessionMatches(session)) return
      while (!result.ok && handoffs) {
        const rejectedIndex = rejectedHandoffIndex(result.error.path)
        if (
          rejectedIndex === null ||
          rejectedIndex < 0 ||
          rejectedIndex >= activeHandoffIds.length
        ) {
          break
        }
        const [rejectedTargetId] =
          activeHandoffIds.splice(rejectedIndex, 1)
        this.continuing.delete(rejectedTargetId)
        this.requestedHandoffs.delete(rejectedTargetId)
        this.requestedMorphs.delete(rejectedTargetId)
        handoffs = activeHandoffIds.length > 0
          ? wireHandoffs(activeHandoffIds)
          : undefined
        result = await replace()
        if (!this.isCurrent(epoch, cancellation) || !this.sessionMatches(session)) return
      }
      if (!result.ok && visibilityTransitions) {
        this.requestedVisibilityTransitions.clear()
        this.requestedVisibilityRevision = -1
        this.acceptedVisibilityTransitions = Object.freeze([])
        this.emitStatus()
        visibilityTransitions = undefined
        result = await replace()
        if (!this.isCurrent(epoch, cancellation) || !this.sessionMatches(session)) return
      }
      if (!result.ok && handoffs) {
        this.clearHandoffState()
        activeHandoffIds = []
        handoffs = undefined
        result = await replace()
        if (!this.isCurrent(epoch, cancellation) || !this.sessionMatches(session)) return
      }
      if (!result.ok) {
        this.sessionFailed(result.error.code, result.error.message)
        return
      }
      if (result.value.generation !== generation) {
        this.sessionFailed("stale-generation", "Replacement acknowledged the wrong generation")
        return
      }
      const current = this.session
      if (!current || !this.sessionMatches(session)) return
      this.session = Object.freeze({
        ...current,
        generation,
        expiresAtMs: result.value.expiresAtMs,
      })
      this.owner = result.value.owner
      this.publishedRevision = revision
      this.resolved.clear()
      this.drawn.clear()
      this.inactive.clear()
      const acceptedHandoffs = new Set(
        (result.value.handoffs ?? [])
          .filter((handoff) =>
            activeHandoffIds.includes(handoff.targetId) &&
            handoff.sourceGeneration === session.generation &&
            handoff.successorGeneration === generation &&
            handoff.state === "retained"
          )
          .map(({ targetId }) => targetId),
      )
      const acceptedMorphs = (result.value.handoffs ?? [])
        .flatMap((handoff) => {
          const requested = requestedMorphs.get(handoff.targetId)
          return (
              requested &&
              handoff.morph &&
              handoff.morph.transitionId === requested.transitionId &&
              handoff.morph.coordinateSpace ===
                (requested.coordinateSpace ?? "surface-local") &&
              handoff.morph.state === "active"
            )
            ? [handoff.morph]
            : []
        })
      const acceptedVisibility =
        (result.value.visibilityTransitions ?? [])
          .filter((transition) => {
            const requested =
              requestedVisibility.get(transition.targetId)
            return (
              requested !== undefined &&
              transition.transitionId === requested.transitionId &&
              transition.sourceGeneration === session.generation &&
              transition.successorGeneration === generation &&
              transition.direction === requested.direction &&
              (transition.state === "armed" ||
                transition.state === "active")
            )
          })
      if (revision === this.desiredRevision) {
        this.continuing = acceptedHandoffs
        this.retained = new Set(acceptedHandoffs)
        this.acceptedHandoffRevision = revision
        this.acceptedHandoffs = new Set(acceptedHandoffs)
        this.acceptedMorphs = Object.freeze(acceptedMorphs)
        this.acceptedVisibilityTransitions =
          Object.freeze(acceptedVisibility)
      }
      if (this.requestedVisibilityRevision === revision) {
        this.requestedVisibilityTransitions.clear()
        this.requestedVisibilityRevision = -1
      }
      if (this.requestedHandoffRevision === revision) {
        this.requestedHandoffs.clear()
        this.requestedMorphs.clear()
        this.requestedHandoffRevision = -1
        this.requestedHandoffSourceGeneration = null
      }
      this.inspectionAttempts = 0
      this.lastSynchronization =
        targets.length === 0 ? "published-empty-generation" : "generation-published"
      this.setPhase(
        targets.length === 0 ? "session-active" : "awaiting-target-resolution",
      )
      this.scheduleSessionTimers()
      if (targets.length > 0 && revision === this.desiredRevision) {
        if (
          acceptedMorphs.length > 0 ||
          acceptedVisibility.length > 0
        ) {
          this.requestInspection()
        } else {
          await this.refreshReadiness()
        }
      }
    }
  }

  private scheduleSessionTimers(): void {
    this.heartbeatTask?.cancel()
    this.leaseTask?.cancel()
    const session = this.session
    if (!session || !this.running) return
    this.heartbeatTask = this.scheduler.schedule(
      Math.max(1, Math.floor(session.leaseMs / 2)),
      () => void this.heartbeatNow(),
    )
    this.leaseTask = this.scheduler.schedule(
      Math.max(1, session.expiresAtMs - this.clock.nowMs()),
      () => {
        if (this.session === session && this.clock.nowMs() >= session.expiresAtMs) {
          this.sessionFailed("lease-expired", "Fluid Glass session lease expired")
        }
      },
    )
  }

  private async waitForVisibilityActivation(
    accepted: FluidGlassVisibilityTransition,
  ): Promise<FluidGlassVisibilityTransition | null> {
    const session = this.session
    if (!session) return null
    const deadline = this.clock.nowMs() + this.visibilityTransitionTimeoutMs
    while (
      this.running &&
      this.session === session &&
      this.clock.nowMs() <= deadline
    ) {
      const cancellation = new CancellationController()
      const inspection = await this.client.inspectTarget(
        session,
        accepted.targetId,
        cancellation.signal,
      )
      if (!inspection.ok) return null
      const transition = inspection.value.visibilityTransition
      if (
        transition?.transitionId !== accepted.transitionId ||
        transition.successorGeneration !== session.generation
      ) {
        return null
      }
      if (transition.state === "active") return transition
      if (transition.state === "completed") return transition
      if (
        transition.state === "failed" ||
        transition.state === "superseded"
      ) {
        return null
      }
      await new Promise<void>((resolve) => {
        this.scheduler.schedule(16, resolve)
      })
    }
    return null
  }

  private sessionFailed(code: string, message: string): void {
    this.invalidateSession()
    this.fail("degraded", code, message)
    this.scheduleReconnect()
  }

  private connectionFailed(code: string, message: string): void {
    this.pluginAvailable = false
    this.protocolCompatible = false
    this.presentationHandoffSupported = false
    this.presentationMorphSupported = false
    this.presentationOutputLocalMorphSupported = false
    this.visibilityTransitionSupported = false
    this.visibilityTransitionMaximumDurationMs = 0
    this.visibilityTransitionTimeoutMs = 0
    this.presentationHandoffTimeoutMs = 0
    this.rendererReady = false
    this.invalidateSession()
    this.fail("degraded", code, message)
    this.scheduleReconnect()
  }

  private scheduleReconnect(delay?: number): void {
    if (!this.running || !this.transportActive) return
    const fastAttemptsExhausted =
      this.retryAttempts >= this.retryPolicy.maximumAttempts
    if (fastAttemptsExhausted) {
      this.setPhase("plugin-unavailable")
    }
    const attempt = Math.min(
      this.retryAttempts,
      Math.max(0, this.retryPolicy.maximumAttempts - 1),
    )
    if (!fastAttemptsExhausted) {
      this.retryAttempts += 1
    }
    const retryDelay =
      delay ??
      (fastAttemptsExhausted
        ? (this.retryPolicy.unavailableDelayMs ?? 5_000)
        : this.retryPolicy.baseDelayMs * 2 ** attempt)
    this.retryTask?.cancel()
    this.retryTask = this.scheduler.schedule(retryDelay, () => void this.connectNow())
  }

  private fail(
    phase: FluidGlassPhase,
    code: string,
    message: string,
  ): void {
    this.resolved.clear()
    this.drawn.clear()
    this.inactive.clear()
    this.clearHandoffState()
    this.lastError = { code, message }
    this.setPhase(phase)
    this.diagnostics.warning("fluidglass-state", message, { code, phase })
  }

  private invalidateSession(): void {
    this.session = null
    this.owner = null
    this.publishedRevision = -1
    this.resolved.clear()
    this.drawn.clear()
    this.inactive.clear()
    this.clearHandoffState()
    this.maximumReadinessSequence = 0
    this.cancelSessionTimers()
    this.inspectionTask?.cancel()
    this.inspectionTask = null
    this.inspectionPromise = null
    this.inspectionRequested = false
    this.inspectionAttempts = 0
    this.operationEpoch += 1
    this.operationCancellation?.cancel()
    this.operationCancellation = null
  }

  private cancelSessionTimers(): void {
    this.heartbeatTask?.cancel()
    this.heartbeatTask = null
    this.leaseTask?.cancel()
    this.leaseTask = null
  }

  private cancelAll(): void {
    this.operationEpoch += 1
    this.operationCancellation?.cancel()
    this.operationCancellation = null
    this.cancelSessionTimers()
    this.retryTask?.cancel()
    this.retryTask = null
    this.inspectionTask?.cancel()
    this.inspectionTask = null
    this.inspectionPromise = null
    this.inspectionRequested = false
  }

  private newOperation(replace = true): CancellationController {
    if (replace) {
      this.operationCancellation?.cancel()
      this.operationCancellation = new CancellationController()
    } else if (
      !this.operationCancellation ||
      this.operationCancellation.signal.cancelled
    ) {
      this.operationCancellation = new CancellationController()
    }
    return this.operationCancellation
  }

  private isCurrent(
    epoch: number,
    cancellation: CancellationController,
  ): boolean {
    return (
      this.running &&
      epoch === this.operationEpoch &&
      !cancellation.signal.cancelled
    )
  }

  private targetsEqual(next: ReadonlyMap<string, FluidGlassLayerTarget>): boolean {
    if (next.size !== this.desired.size) return false
    for (const [id, target] of next) {
      const current = this.desired.get(id)
      if (!current || JSON.stringify(current) !== JSON.stringify(target)) {
        return false
      }
    }
    return true
  }

  private sessionMatches(session: FluidGlassSession): boolean {
    return (
      this.session?.sessionId === session.sessionId &&
      this.session.token === session.token &&
      this.session.generation === session.generation
    )
  }

  private isLostSessionError(code: string): boolean {
    return code === "session-not-found" || code === "invalid-token"
  }

  private setPhase(phase: FluidGlassPhase): void {
    if (this.phase !== phase) {
      this.phase = phase
      this.diagnostics.debug("fluidglass-transition", "Fluid Glass service state changed", {
        phase,
      })
      this.emitStatus()
    }
  }

  private onEventNotification(event: HyprlandEventMonitorListener): void {
    if (!this.running || !this.configured) return
    if (event.kind === "connection") {
      this.eventConnection = event.state
      if (event.state === "disconnected") {
        this.resolved.clear()
        this.drawn.clear()
        this.inactive.clear()
        this.clearHandoffState()
        this.lastSynchronization = "event-disconnected"
        this.lastError = {
          code: "event-disconnected",
          message: "Hyprland event notifications disconnected; readiness must be revalidated",
        }
        this.setPhase("degraded")
      } else if (event.state === "connected") {
        this.lastSynchronization = "event-connected"
        this.requestInspection()
      }
      this.emitStatus()
      return
    }
    if (event.kind === "fluid-glass") {
      if (event.signal === "farewell") {
        this.notifyPluginReload()
      } else {
        this.lastSynchronization = "event-reinspection"
        this.requestInspection()
      }
      return
    }
    if (
      event.kind === "workspace" ||
      event.kind === "workspace-uncertain" ||
      event.kind === "attachment" ||
      event.kind === "attachment-uncertain"
    ) {
      return
    }
    this.lastSynchronization = event.reason
    this.requestInspection()
  }

  private requestInspection(): void {
    if (!this.session || !this.running) return
    this.inspectionTask?.cancel()
    this.inspectionTask = null
    if (this.inspectionPromise) {
      this.inspectionRequested = true
      return
    }
    this.inspectionRequested = false
    const inspection = this.refreshReadiness()
    this.inspectionPromise = inspection
    const finished = (): void => {
      if (this.inspectionPromise !== inspection) return
      this.inspectionPromise = null
      if (this.inspectionRequested) {
        this.inspectionRequested = false
        this.requestInspection()
      }
    }
    void inspection.then(finished, finished)
  }

  private scheduleInspection(): void {
    if (!this.running || !this.session || this.desired.size === 0) return
    if (this.inspectionAttempts >= 40) {
      // The plugin knows why it never drew. Reporting a generic timeout when
      // it has already said "offscreen" or "suppressed" is what sent the last
      // investigation looking for a slow draw that was never going to happen.
      const [targetId, reason] = [...this.inactive][0] ?? []
      const inactive = targetId !== undefined && reason !== undefined
      this.lastSynchronization = inactive ? "targets-inactive" : "inspection-timeout"
      this.lastError = inactive
        ? {
            code: "target-inactive",
            message: `HyprFluidGlass will not draw ${targetId}: ${reason}`,
          }
        : {
            code: "inspection-timeout",
            message: "Fluid Glass target did not reach drawn readiness in time",
          }
      this.emitStatus()
      return
    }
    const delay = Math.min(1_000, 100 + this.inspectionAttempts * 50)
    this.inspectionAttempts += 1
    this.inspectionTask?.cancel()
    this.inspectionTask = this.scheduler.schedule(delay, () => {
      this.inspectionTask = null
      this.requestInspection()
    })
  }

  private emitStatus(): void {
    const current = this.status
    for (const listener of this.statusListeners) listener(current)
  }

  private clearHandoffState(): void {
    this.continuing.clear()
    this.retained.clear()
    this.requestedHandoffs.clear()
    this.requestedHandoffRevision = -1
    this.requestedHandoffSourceGeneration = null
    this.acceptedHandoffRevision = -1
    this.acceptedHandoffs.clear()
    this.requestedMorphs.clear()
    this.acceptedMorphs = Object.freeze([])
    this.requestedVisibilityTransitions.clear()
    this.requestedVisibilityRevision = -1
    this.acceptedVisibilityTransitions = Object.freeze([])
  }
}
