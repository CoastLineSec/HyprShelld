import type { DiagnosticService } from "../../diagnostics/DiagnosticService.ts"
import type {
  FluidGlassScheduler as Scheduler,
  ScheduledTask,
} from "../fluidglass/scheduler.ts"
import {
  CancellationController,
} from "../process/CommandRunner.ts"
import type { HyprlandClient } from "./HyprlandClient.ts"
import type {
  HyprlandEventMonitor,
  HyprlandEventMonitorListener,
} from "./HyprlandEventMonitor.ts"
import type {
  HyprlandFailureCode,
  HyprlandStatus,
} from "./types.ts"
import {
  affectsAttachment,
  resolveMonitorAttachmentStatus,
} from "./monitorAttachment.ts"

function statusEquals(
  left: HyprlandStatus,
  right: HyprlandStatus,
): boolean {
  return left === right || JSON.stringify(left) === JSON.stringify(right)
}

const INITIAL_STATUS: HyprlandStatus = Object.freeze({
  available: false,
  activeWorkspace: null,
  workspaces: Object.freeze([]),
  attachments: Object.freeze([]),
  failure: null,
})

export class HyprlandService {
  private readonly client: HyprlandClient
  private readonly diagnostics: DiagnosticService
  private readonly events: HyprlandEventMonitor
  private readonly scheduler: Scheduler
  private cancellation: CancellationController | null = null
  private serviceStatus: HyprlandStatus = INITIAL_STATUS
  private readonly listeners = new Set<(status: HyprlandStatus) => void>()
  private stopEvents: (() => void) | null = null
  private refreshTask: ScheduledTask | null = null
  private refreshTaskDelayMs = 0
  private refreshPromise: Promise<void> | null = null
  private refreshRequested = false
  private retryAttempts = 0
  private lastSkippedEntries = 0
  private epoch = 0
  private refreshRevision = 0
  private running = false

  constructor(
    client: HyprlandClient,
    diagnostics: DiagnosticService,
    events: HyprlandEventMonitor,
    scheduler: Scheduler,
  ) {
    this.client = client
    this.diagnostics = diagnostics
    this.events = events
    this.scheduler = scheduler
  }

  get status(): HyprlandStatus {
    return this.serviceStatus
  }

  subscribeStatus(listener: (status: HyprlandStatus) => void): () => void {
    this.listeners.add(listener)
    listener(this.serviceStatus)
    return () => this.listeners.delete(listener)
  }

  async start(): Promise<void> {
    this.stop()
    this.running = true
    this.epoch += 1
    this.refreshRevision += 1
    this.stopEvents = this.events.subscribe((event) => this.onEvent(event))
    await this.refreshAuthoritative()
  }

  stop(): void {
    this.running = false
    this.epoch += 1
    this.refreshRevision += 1
    this.cancellation?.cancel()
    this.cancellation = null
    this.refreshTask?.cancel()
    this.refreshTask = null
    this.refreshPromise = null
    this.refreshRequested = false
    this.retryAttempts = 0
    this.stopEvents?.()
    this.stopEvents = null
    this.setStatus(INITIAL_STATUS)
  }

  private requestRefresh(delayMs = 40): void {
    if (!this.running) return
    // The revision bump discards any in-flight result: a snapshot whose
    // collection overlaps the event that triggered this request could apply
    // out of order and flash a stale attachment before the follow-up
    // corrects it. One wasted round trip per burst is the price of ordered
    // application.
    this.refreshRevision += 1
    if (this.refreshTask) {
      // An urgent request must not wait out a longer pending delay.
      if (delayMs >= this.refreshTaskDelayMs) return
      this.refreshTask.cancel()
      this.refreshTask = null
    }
    this.refreshTaskDelayMs = delayMs
    this.refreshTask = this.scheduler.schedule(delayMs, () => {
      this.refreshTask = null
      void this.refreshAuthoritative()
    })
  }

  private refreshAuthoritative(): Promise<void> {
    this.refreshTask?.cancel()
    this.refreshTask = null
    if (!this.running) return Promise.resolve()
    if (this.refreshPromise) {
      this.refreshRequested = true
      return this.refreshPromise
    }

    const revision = this.refreshRevision
    const refresh = this.refreshOnce(revision)
    this.refreshPromise = refresh
    const finished = (): void => {
      if (this.refreshPromise !== refresh) return
      this.refreshPromise = null
      if (this.refreshRequested) {
        this.refreshRequested = false
        this.requestRefresh(1)
      }
    }
    void refresh.then(finished, finished)
    return refresh
  }

  private async refreshOnce(revision: number): Promise<void> {
    const epoch = this.epoch
    const cancellation = new CancellationController()
    this.cancellation?.cancel()
    this.cancellation = cancellation
    const [result, clientResult] = await Promise.all([
      this.client.monitorWorkspaces(cancellation.signal),
      this.client.monitorAttachmentClients(cancellation.signal),
    ])
    if (
      !this.running ||
      this.epoch !== epoch ||
      this.refreshRevision !== revision ||
      this.cancellation !== cancellation ||
      cancellation.signal.cancelled
    ) {
      return
    }
    this.cancellation = null
    if (result.ok) {
      if (!clientResult.ok) {
        this.setUnavailable(clientResult.code, clientResult.message)
        if (
          clientResult.code !== "cancelled" &&
          this.retryAttempts < 3
        ) {
          const delay = 100 * 2 ** this.retryAttempts
          this.retryAttempts += 1
          this.requestRefresh(delay)
        }
        return
      }
      this.retryAttempts = 0
      // Report shape drift once per change, not once per refresh: a
      // permanently odd client would otherwise warn at event rate.
      const skippedEntries =
        (result.skipped ?? 0) + (clientResult.skipped ?? 0)
      if (skippedEntries !== this.lastSkippedEntries) {
        this.lastSkippedEntries = skippedEntries
        if (skippedEntries > 0) {
          this.diagnostics.warning(
            "hyprland-entries-skipped",
            "Hyprland reported entries with an unexpected shape; they were ignored",
            {
              monitors: result.skipped ?? 0,
              clients: clientResult.skipped ?? 0,
            },
          )
        }
      }
      const activeWorkspace =
        result.value.find(({ focused }) => focused) ?? null
      const attachments = resolveMonitorAttachmentStatus(
        result.value.map(({ monitor, id }) => ({
          name: monitor,
          activeWorkspaceId: id,
        })),
        clientResult.value,
      )
      const changed = this.setStatus(Object.freeze({
        available: true,
        activeWorkspace,
        workspaces: result.value,
        attachments,
        failure: null,
      }))
      // Once per change, not once per refresh: steady state would otherwise
      // write this line at event rate.
      if (changed) {
        this.diagnostics.info(
          "hyprland-available",
          "Hyprland monitor workspace state is available",
          {
            monitors: result.value.length,
            attached: attachments.filter(
              ({ attachment }) => attachment === "attached"
            ).length,
          },
        )
      }
      return
    }

    this.setUnavailable(result.code, result.message)
    if (result.code !== "cancelled" && this.retryAttempts < 3) {
      const delay = 100 * 2 ** this.retryAttempts
      this.retryAttempts += 1
      this.requestRefresh(delay)
    }
  }

  private onEvent(event: HyprlandEventMonitorListener): void {
    if (!this.running) return
    if (event.kind === "connection") {
      if (event.state === "disconnected") {
        this.refreshRevision += 1
        this.cancellation?.cancel()
        this.cancellation = null
        this.refreshTask?.cancel()
        this.refreshTask = null
        this.setUnavailable(
          "command-failed",
          "Hyprland event connection is unavailable",
        )
      } else if (event.state === "connected") {
        this.retryAttempts = 0
        this.requestRefresh(1)
      }
      return
    }
    if (event.kind === "workspace" || event.kind === "workspace-uncertain") {
      this.requestRefresh(event.kind === "workspace" ? 40 : 1)
      return
    }
    if (
      event.kind === "attachment" &&
      affectsAttachment(event.eventName)
    ) {
      this.requestRefresh(40)
      return
    }
    if (event.kind === "attachment-uncertain") {
      this.requestRefresh(1)
    }
  }

  private setUnavailable(
    code: HyprlandFailureCode,
    message: string,
  ): void {
    this.setStatus(Object.freeze({
      available: false,
      activeWorkspace: null,
      workspaces: Object.freeze([]),
      attachments: this.serviceStatus.attachments,
      failure: Object.freeze({ code, message }),
    }))
    this.diagnostics.warning(
      "hyprland-unavailable",
      "Hyprland workspace state is temporarily unavailable",
      { code },
    )
  }

  private setStatus(status: HyprlandStatus): boolean {
    // Value comparison, not identity: every refresh builds a fresh object,
    // and notifying on identical values walks every subscriber's
    // reconciliation for nothing.
    if (statusEquals(this.serviceStatus, status)) return false
    this.serviceStatus = status
    for (const listener of this.listeners) listener(status)
    return true
  }
}
