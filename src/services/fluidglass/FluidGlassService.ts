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
  FluidGlassRuntimeStatus,
  FluidGlassMaterial,
  FluidGlassPhase,
  FluidGlassProtocolClient,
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

// The plugin has no event channel; a steady poll keeps the per-output gate
// honest. One `status` round trip per interval, only while a session lives.
const LIVENESS_POLL_MS = 1_000

const DEFAULT_RETRY: FluidGlassRetryPolicy = Object.freeze({
  maximumAttempts: 3,
  baseDelayMs: 250,
  unavailableDelayMs: 5_000,
})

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
  private targetLiveness = false
  // Level-triggered gate feeds. Publishes never clear these; only observed
  // rows, loss of the session or plugin, or an explicit stop may change them.
  private drawingOutputs: ReadonlySet<string> = new Set()
  private drawingTargets: ReadonlySet<string> = new Set()
  private rendererReady = false
  private running = false
  private phase: FluidGlassPhase = "closed"
  private material: FluidGlassMaterial = buildWireMaterial(
    DEFAULT_CONFIG.fluidGlass.material,
  )
  private desired = new Map<string, FluidGlassLayerTarget>()
  private desiredRevision = 0
  private publishedRevision = -1
  private session: FluidGlassSession | null = null
  private owner: string | null = null
  private operationEpoch = 0
  private operationCancellation: CancellationController | null = null
  private publishPromise: Promise<void> | null = null
  private heartbeatTask: ScheduledTask | null = null
  private leaseTask: ScheduledTask | null = null
  private retryTask: ScheduledTask | null = null
  private livenessTask: ScheduledTask | null = null
  private livenessPromise: Promise<void> | null = null
  private livenessRequested = false
  private retryAttempts = 0
  private eventConnection: FluidGlassStatus["eventConnection"] = "stopped"
  private compositorInstance: string | null = null
  private lastSynchronization = "not-started"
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
      drawingOutputs: Object.freeze(
        [...this.drawingOutputs].sort((left, right) =>
          left.localeCompare(right)
        ),
      ),
      drawingTargets: Object.freeze(
        [...this.drawingTargets].sort((left, right) =>
          left.localeCompare(right)
        ),
      ),
      targetLiveness: this.targetLiveness,
      rendererReady: this.rendererReady,
      eventConnection: this.eventConnection,
      phase: this.phase,
      desiredTargets: this.desired.size,
      activeGeneration: this.session?.generation ?? null,
      lastSynchronization: this.lastSynchronization,
      compositorInstance: this.compositorInstance,
      lastError: this.lastError ? Object.freeze({ ...this.lastError }) : null,
    })
  }

  subscribeStatus(listener: (status: FluidGlassStatus) => void): () => void {
    this.statusListeners.add(listener)
    listener(this.status)
    return () => this.statusListeners.delete(listener)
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
    this.targetLiveness = false
    this.clearOutputLiveness()
    this.rendererReady = false
    this.eventConnection = "stopped"
    this.lastSynchronization = options.enabled ? "starting" : "disabled"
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
  ): Promise<void> {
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
          // An absent geometry must stay absent rather than becoming an empty
          // object: the compositor reads "no rect" as "use the surface", and an
          // empty rect would be a zero-sized one.
          ...(target.geometry
            ? { geometry: Object.freeze({ ...target.geometry }) }
            : {}),
        }),
      )
    }
    if (this.targetsEqual(next)) {
      if (this.publishPromise) {
        await this.publishPromise
      }
      return
    }
    this.desired = next
    this.desiredRevision += 1
    // Deliberately no gate reset here: a publish is not evidence that glass
    // stopped drawing, and observed liveness rows are the only writers.
    this.emitStatus()
    if (this.session && this.transportActive) {
      await this.reconcile()
    }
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
      this.targetLiveness = false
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
    this.targetLiveness = false
    this.clearOutputLiveness()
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
      // The per-output liveness rows are the presentation gate; a plugin
      // that cannot serve them cannot confirm glass, so the shell treats it
      // exactly like one that speaks the wrong protocol.
      capabilities.value.outputLiveness &&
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
    this.targetLiveness = capabilities.value.targetLiveness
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

  async refreshLiveness(): Promise<void> {
    const session = this.session
    if (!session || !this.running) return
    const epoch = this.operationEpoch
    const cancellation = this.newOperation(false)
    const runtimeStatus = await this.client.runtimeStatus(cancellation.signal)
    if (!this.isCurrent(epoch, cancellation)) return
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
    if (!this.sessionMatches(session)) return
    this.applyLiveness(runtimeStatus.value)
    this.lastError = null
    this.lastSynchronization = "liveness-confirmed"
    this.setPhase("session-active")
    this.emitStatus()
    this.scheduleLivenessPoll()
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
    this.targetLiveness = false
    this.clearOutputLiveness()
    this.rendererReady = false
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
    this.clearOutputLiveness()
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
      this.setPhase("publishing-generation")
      const result = await this.client.replaceSession(
        session, {
          generation,
          materials: { bar: this.material },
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
      this.lastSynchronization =
        targets.length === 0 ? "published-empty-generation" : "generation-published"
      this.setPhase("session-active")
      this.scheduleSessionTimers()
      if (targets.length > 0 && revision === this.desiredRevision) {
        await this.refreshLiveness()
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
    this.pluginAvailable = false
    this.protocolCompatible = false
    this.targetLiveness = false
    this.clearOutputLiveness()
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
    this.clearOutputLiveness()
    this.lastError = { code, message }
    this.setPhase(phase)
    this.diagnostics.warning("fluidglass-state", message, { code, phase })
  }

  /**
   * Applies observed liveness rows. Level-triggered by design: the gate
   * changes only when the plugin says so, never because the shell published.
   */
  private applyLiveness(status: FluidGlassRuntimeStatus): void {
    const outputs = status.outputs
    const next = new Set(
      outputs.filter(({ drawing }) => drawing).map(({ name }) => name),
    )
    const nextTargets = new Set<string>()
    const session = this.session
    if (this.targetLiveness && session && this.owner) {
      for (const target of status.targets) {
        if (
          target.owner === this.owner &&
          target.sessionGeneration === session.generation &&
          target.presentations.some(({ drawing }) => drawing)
        ) {
          nextTargets.add(target.targetId)
        }
      }
    }
    const outputsChanged = next.size !== this.drawingOutputs.size ||
      [...next].some((name) => !this.drawingOutputs.has(name))
    const targetsChanged = nextTargets.size !== this.drawingTargets.size ||
      [...nextTargets].some((id) => !this.drawingTargets.has(id))
    if (outputsChanged || targetsChanged) {
      this.drawingOutputs = next
      this.drawingTargets = nextTargets
      this.emitStatus()
    }
  }

  private clearOutputLiveness(): void {
    if (this.drawingOutputs.size > 0 || this.drawingTargets.size > 0) {
      this.drawingOutputs = new Set()
      this.drawingTargets = new Set()
    }
  }

  private invalidateSession(): void {
    this.clearOutputLiveness()
    this.session = null
    this.owner = null
    this.publishedRevision = -1
    this.cancelSessionTimers()
    this.livenessTask?.cancel()
    this.livenessTask = null
    this.livenessPromise = null
    this.livenessRequested = false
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
    this.livenessTask?.cancel()
    this.livenessTask = null
    this.livenessPromise = null
    this.livenessRequested = false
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
        this.clearOutputLiveness()
        this.lastSynchronization = "event-disconnected"
        this.lastError = {
          code: "event-disconnected",
          message: "Hyprland event notifications disconnected; readiness must be revalidated",
        }
        this.setPhase("degraded")
      } else if (event.state === "connected") {
        this.lastSynchronization = "event-connected"
        this.requestLiveness()
      }
      this.emitStatus()
      return
    }
    if (event.kind === "fluid-glass") {
      if (event.signal === "farewell") {
        this.notifyPluginReload()
      } else {
        this.lastSynchronization = "event-reinspection"
        this.requestLiveness()
      }
      return
    }
    if (
      event.kind === "workspace" ||
      event.kind === "workspace-uncertain" ||
      event.kind === "attachment" ||
      event.kind === "attachment-uncertain" ||
      event.kind === "config"
    ) {
      return
    }
    this.lastSynchronization = event.reason
    this.requestLiveness()
  }

  private requestLiveness(): void {
    if (!this.session || !this.running) return
    this.livenessTask?.cancel()
    this.livenessTask = null
    if (this.livenessPromise) {
      this.livenessRequested = true
      return
    }
    this.livenessRequested = false
    const refresh = this.refreshLiveness()
    this.livenessPromise = refresh
    const finished = (): void => {
      if (this.livenessPromise !== refresh) return
      this.livenessPromise = null
      if (this.livenessRequested) {
        this.livenessRequested = false
        this.requestLiveness()
      }
    }
    void refresh.then(finished, finished)
  }

  private scheduleLivenessPoll(): void {
    if (!this.running || !this.session) return
    this.livenessTask?.cancel()
    this.livenessTask = this.scheduler.schedule(LIVENESS_POLL_MS, () => {
      this.livenessTask = null
      this.requestLiveness()
    })
  }
  private emitStatus(): void {
    const current = this.status
    for (const listener of this.statusListeners) listener(current)
  }


}
