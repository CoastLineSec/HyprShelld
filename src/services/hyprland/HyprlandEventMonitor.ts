import type { FluidGlassScheduler, ScheduledTask } from "../fluidglass/scheduler.ts"
import {
  HyprlandEventStream,
  type HyprlandEventNotification,
} from "./EventStream.ts"

export type HyprlandEventConnectionState =
  | "stopped"
  | "connecting"
  | "connected"
  | "disconnected"

export interface HyprlandEventConnection {
  close(): void
}

export interface HyprlandEventConnectionHandlers {
  readonly onData: (chunk: string) => void
  readonly onClose: () => void
  readonly onError: () => void
}

export interface HyprlandEventConnector {
  connect(
    socketPath: string,
    handlers: HyprlandEventConnectionHandlers,
  ): Promise<HyprlandEventConnection>
  cancelPending?(): void
}

export type HyprlandEventMonitorListener =
  | Readonly<{
      kind: "connection"
      state: HyprlandEventConnectionState
    }>
  | HyprlandEventNotification

export class HyprlandEventMonitor {
  private readonly connector: HyprlandEventConnector
  private readonly scheduler: FluidGlassScheduler
  private readonly baseReconnectMs: number
  private readonly maximumReconnectMs: number
  private readonly listeners = new Set<(event: HyprlandEventMonitorListener) => void>()
  private readonly stream = new HyprlandEventStream()
  private running = false
  private epoch = 0
  private attempts = 0
  private socketPath = ""
  private connection: HyprlandEventConnection | null = null
  private reconnectTask: ScheduledTask | null = null
  private state: HyprlandEventConnectionState = "stopped"

  constructor(
    connector: HyprlandEventConnector,
    scheduler: FluidGlassScheduler,
    baseReconnectMs = 100,
    maximumReconnectMs = 5_000,
  ) {
    this.connector = connector
    this.scheduler = scheduler
    this.baseReconnectMs = baseReconnectMs
    this.maximumReconnectMs = maximumReconnectMs
  }

  get connectionState(): HyprlandEventConnectionState {
    return this.state
  }

  subscribe(listener: (event: HyprlandEventMonitorListener) => void): () => void {
    this.listeners.add(listener)
    listener({ kind: "connection", state: this.state })
    return () => this.listeners.delete(listener)
  }

  start(socketPath: string): void {
    this.stop()
    this.running = true
    this.socketPath = socketPath
    this.attempts = 0
    this.connect()
  }

  stop(): void {
    this.running = false
    this.epoch += 1
    this.connector.cancelPending?.()
    this.reconnectTask?.cancel()
    this.reconnectTask = null
    this.connection?.close()
    this.connection = null
    this.stream.reset()
    this.setState("stopped")
  }

  private connect(): void {
    if (!this.running) return
    const epoch = ++this.epoch
    this.setState("connecting")
    void this.connector.connect(this.socketPath, {
      onData: (chunk) => {
        if (!this.isCurrent(epoch)) return
        for (const notification of this.stream.push(chunk)) {
          this.emit(notification)
        }
      },
      onClose: () => this.connectionEnded(epoch),
      onError: () => this.connectionEnded(epoch),
    }).then((connection) => {
      if (!this.isCurrent(epoch)) {
        connection.close()
        return
      }
      this.connection = connection
      this.attempts = 0
      this.setState("connected")
    }).catch(() => {
      this.connectionEnded(epoch)
    })
  }

  private connectionEnded(epoch: number): void {
    if (!this.isCurrent(epoch)) return
    this.epoch += 1
    this.connection?.close()
    this.connection = null
    this.stream.reset()
    this.setState("disconnected")
    const delay = Math.min(
      this.maximumReconnectMs,
      this.baseReconnectMs * 2 ** Math.min(this.attempts++, 8),
    )
    this.reconnectTask?.cancel()
    this.reconnectTask = this.scheduler.schedule(delay, () => this.connect())
  }

  private isCurrent(epoch: number): boolean {
    return this.running && epoch === this.epoch
  }

  private setState(state: HyprlandEventConnectionState): void {
    if (this.state === state) return
    this.state = state
    this.emit({ kind: "connection", state })
  }

  private emit(event: HyprlandEventMonitorListener): void {
    for (const listener of this.listeners) listener(event)
  }
}
