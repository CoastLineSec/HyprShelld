import type { FluidGlassMaterialConfig } from "../../config/types.ts"
import type { DiagnosticService } from "../../diagnostics/DiagnosticService.ts"
import { CancellationController } from "../process/CommandRunner.ts"
import type { FluidGlassClock, FluidGlassScheduler, ScheduledTask } from "./scheduler.ts"
import type {
  FluidGlassLayerTarget,
  FluidGlassMaterial,
  FluidGlassPhase,
  FluidGlassProtocolClient,
  FluidGlassReadinessEvent,
  FluidGlassSession,
  FluidGlassStatus,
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
  readonly activateProtocol: boolean
  readonly material: FluidGlassMaterialConfig
}

export interface FluidGlassRetryPolicy {
  readonly maximumAttempts: number
  readonly baseDelayMs: number
}

const DEFAULT_RETRY: FluidGlassRetryPolicy = Object.freeze({
  maximumAttempts: 3,
  baseDelayMs: 250,
})

export class FluidGlassService {
  private readonly client: FluidGlassProtocolClient
  private readonly diagnostics: DiagnosticService
  private readonly scheduler: FluidGlassScheduler
  private readonly clock: FluidGlassClock
  private readonly retryPolicy: FluidGlassRetryPolicy
  private configured = false
  private activateProtocol = false
  private running = false
  private phase: FluidGlassPhase = "closed"
  private material: FluidGlassMaterial = {
    glass_level: 0.5,
    tint_enabled: true,
    tint_color: "#DCEBFF",
  }
  private desired = new Map<string, FluidGlassLayerTarget>()
  private desiredRevision = 0
  private publishedRevision = -1
  private drawn = new Set<string>()
  private session: FluidGlassSession | null = null
  private owner: string | null = null
  private operationEpoch = 0
  private operationCancellation: CancellationController | null = null
  private publishPromise: Promise<void> | null = null
  private heartbeatTask: ScheduledTask | null = null
  private leaseTask: ScheduledTask | null = null
  private retryTask: ScheduledTask | null = null
  private retryAttempts = 0
  private lastError: { code: string; message: string } | null = null

  constructor(
    client: FluidGlassProtocolClient,
    diagnostics: DiagnosticService,
    scheduler: FluidGlassScheduler,
    clock: FluidGlassClock,
    retryPolicy: FluidGlassRetryPolicy = DEFAULT_RETRY,
  ) {
    this.client = client
    this.diagnostics = diagnostics
    this.scheduler = scheduler
    this.clock = clock
    this.retryPolicy = retryPolicy
  }

  get status(): FluidGlassStatus {
    return Object.freeze({
      configured: this.configured,
      phase: this.phase,
      desiredTargets: this.desired.size,
      drawnTargets: this.drawn.size,
      activeGeneration: this.session?.generation ?? null,
      fallbackRequired:
        this.desired.size > 0 && this.drawn.size !== this.desired.size,
      lastError: this.lastError ? Object.freeze({ ...this.lastError }) : null,
    })
  }

  isTargetDrawn(targetId: string): boolean {
    return this.drawn.has(targetId)
  }

  async start(options: FluidGlassStartOptions): Promise<void> {
    this.cancelAll()
    this.running = true
    this.configured = options.enabled
    this.activateProtocol = options.activateProtocol
    this.material = {
      glass_level: options.material.glassLevel,
      tint_enabled: options.material.tintEnabled,
      tint_color: options.material.tintColor,
    }
    this.lastError = null
    this.retryAttempts = 0
    this.invalidateSession()

    if (!options.enabled) {
      this.setPhase("disabled")
      return
    }
    if (!options.activateProtocol) {
      this.fail(
        "renderer-not-ready",
        "activation-deferred",
        "Fluid Glass protocol activation is intentionally deferred",
      )
      return
    }
    await this.connectNow()
  }

  async setDesiredTargets(targets: readonly FluidGlassLayerTarget[]): Promise<void> {
    if (!this.running || this.phase === "closing" || this.phase === "closed") {
      return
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
        }),
      )
    }
    if (this.targetsEqual(next)) {
      return
    }
    this.desired = next
    this.desiredRevision += 1
    this.drawn.clear()
    if (this.session && this.activateProtocol) {
      await this.reconcile()
    }
  }

  async connectNow(): Promise<void> {
    if (!this.running || !this.configured || !this.activateProtocol) {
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
    const compatible =
      capabilities.value.protocolVersions.includes(2) &&
      capabilities.value.targetKinds.includes("layer") &&
      capabilities.value.shapes.includes("rounded-rect") &&
      REQUIRED_OPERATIONS.every((operation) =>
        capabilities.value.operations.includes(operation),
      )
    if (!compatible) {
      this.fail(
        "plugin-incompatible",
        "unsupported-capabilities",
        "HyprFluidGlass does not provide the required v2 layer-target contract",
      )
      return
    }
    if (!capabilities.value.renderingReady) {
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
    this.setPhase("session-active")
    this.scheduleSessionTimers()
    await this.reconcile()
  }

  async refreshReadiness(): Promise<void> {
    const session = this.session
    if (!session || this.desired.size === 0 || !this.running) return
    const epoch = this.operationEpoch
    const generation = session.generation
    const cancellation = this.newOperation(false)
    const drawn = new Set<string>()
    let awaitingResolution = false

    for (const targetId of this.desired.keys()) {
      const inspected = await this.client.inspectTarget(session, targetId, cancellation.signal)
      if (!this.isCurrent(epoch, cancellation) || this.session?.generation !== generation) {
        return
      }
      if (!inspected.ok) {
        if (this.isLostSessionError(inspected.error.code)) {
          this.sessionFailed(inspected.error.code, inspected.error.message)
          return
        }
        this.lastError = {
          code: inspected.error.code,
          message: inspected.error.message,
        }
        continue
      }
      const readiness = inspected.value
      if (
        readiness.generation === generation &&
        readiness.owner === this.owner &&
        readiness.targetId === targetId &&
        (readiness.state === "drawn" ||
          (readiness.presentationStates.length > 0 &&
            readiness.presentationStates.every((state) => state === "drawn")))
      ) {
        drawn.add(targetId)
      } else if (
        readiness.presentationStates.length === 0 &&
        (readiness.state === "accepted" || readiness.state === "unresolved")
      ) {
        awaitingResolution = true
      }
    }
    this.drawn = drawn
    this.setPhase(
      drawn.size === this.desired.size
        ? "target-drawn"
        : awaitingResolution
          ? "awaiting-target-resolution"
          : "awaiting-draw-acknowledgement",
    )
  }

  observeReadiness(event: FluidGlassReadinessEvent): void {
    if (
      event.owner !== this.owner ||
      event.generation !== this.session?.generation ||
      !this.desired.has(event.targetId)
    ) {
      return
    }
    if (event.state !== "drawn") {
      this.drawn.delete(event.targetId)
      this.setPhase(
        event.state === "accepted" || event.state === "unresolved"
          ? "awaiting-target-resolution"
          : "awaiting-draw-acknowledgement",
      )
      return
    }
    this.drawn.add(event.targetId)
    if (this.drawn.size === this.desired.size) {
      this.setPhase("target-drawn")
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
    if (!this.running || !this.configured || !this.activateProtocol) return
    this.invalidateSession()
    this.drawn.clear()
    this.setPhase("reconnecting")
    this.scheduleReconnect(0)
  }

  async stop(): Promise<void> {
    if (this.phase === "closed") return
    this.running = false
    this.setPhase("closing")
    const session = this.session
    this.cancelAll()
    this.drawn.clear()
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
    this.publishPromise = this.publishLoop().finally(() => {
      this.publishPromise = null
    })
    return this.publishPromise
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
      this.drawn.clear()
      this.setPhase("publishing-generation")
      const result = await this.client.replaceSession(
        session,
        {
          generation,
          materials: { foundation: this.material },
          targets,
        },
        cancellation.signal,
      )
      if (!this.isCurrent(epoch, cancellation) || !this.sessionMatches(session)) return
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
      this.setPhase(
        targets.length === 0 ? "session-active" : "awaiting-target-resolution",
      )
      this.scheduleSessionTimers()
      if (targets.length > 0 && revision === this.desiredRevision) {
        await this.refreshReadiness()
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

  private sessionFailed(code: string, message: string): void {
    this.invalidateSession()
    this.fail("degraded", code, message)
    this.scheduleReconnect()
  }

  private connectionFailed(code: string, message: string): void {
    this.invalidateSession()
    this.fail("degraded", code, message)
    this.scheduleReconnect()
  }

  private scheduleReconnect(delay?: number): void {
    if (!this.running || !this.activateProtocol) return
    if (this.retryAttempts >= this.retryPolicy.maximumAttempts) {
      this.setPhase("plugin-unavailable")
      return
    }
    const attempt = this.retryAttempts++
    const retryDelay = delay ?? this.retryPolicy.baseDelayMs * 2 ** attempt
    this.retryTask?.cancel()
    this.retryTask = this.scheduler.schedule(retryDelay, () => void this.connectNow())
  }

  private fail(
    phase: FluidGlassPhase,
    code: string,
    message: string,
  ): void {
    this.drawn.clear()
    this.lastError = { code, message }
    this.setPhase(phase)
    this.diagnostics.warning("fluidglass-state", message, { code, phase })
  }

  private invalidateSession(): void {
    this.session = null
    this.owner = null
    this.publishedRevision = -1
    this.drawn.clear()
    this.cancelSessionTimers()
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
    }
  }
}
