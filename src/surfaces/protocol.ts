import type { SurfaceHostConfiguration, SurfaceHostStatus } from "./SurfaceHost.ts"

// Supervisor/surfaces messages, one JSON object per line.
//
// Status is a query result, not an event. It crosses this channel only when
// something asks for it, so traffic is proportional to commands rather than to
// render churn — an earlier push-on-change design put thousands of multi-
// kilobyte snapshots through the pipe and deadlocked on its own back-pressure.
//
// The child's stdout carries this stream and nothing else. GJS routes both
// console.log and console.error through the GLib log system to stderr, so
// diagnostics reach the journal without touching the channel — but a bare
// print() in the surfaces process would corrupt it.

export type SupervisorMessage =
  | {
      readonly type: "configure"
      readonly id: number
      readonly configuration: SurfaceHostConfiguration
    }
  | { readonly type: "status"; readonly id: number }
  | { readonly type: "stop" }

export type SurfaceMessage =
  | { readonly type: "ready" }
  | {
      readonly type: "result"
      readonly id: number
      readonly status?: SurfaceHostStatus
      readonly error?: string
    }

export function encodeMessage(
  message: SupervisorMessage | SurfaceMessage,
): string {
  // JSON.stringify cannot emit a raw newline, so one message is always one
  // line and a partial write can never be mistaken for a complete message.
  return `${JSON.stringify(message)}\n`
}

function parsed(line: string): Record<string, unknown> | null {
  const trimmed = line.trim()
  if (trimmed.length === 0) return null
  let value: unknown
  try {
    value = JSON.parse(trimmed)
  } catch {
    return null
  }
  if (typeof value !== "object" || value === null || Array.isArray(value)) {
    return null
  }
  return value as Record<string, unknown>
}

export function parseSupervisorMessage(line: string): SupervisorMessage | null {
  const value = parsed(line)
  if (!value) return null
  if (value.type === "stop") return { type: "stop" }
  if (typeof value.id !== "number" || !Number.isSafeInteger(value.id)) {
    return null
  }
  if (value.type === "status") {
    return { type: "status", id: value.id }
  }
  if (value.type === "configure") {
    const configuration = value.configuration
    if (
      typeof configuration !== "object" ||
      configuration === null ||
      Array.isArray(configuration)
    ) {
      return null
    }
    const candidate = configuration as Record<string, unknown>
    if (
      !Array.isArray(candidate.panels) ||
      candidate.panels.length === 0 ||
      typeof candidate.fluidGlass !== "object" ||
      candidate.fluidGlass === null ||
      typeof candidate.animations !== "object" ||
      candidate.animations === null
    ) {
      return null
    }
    return {
      type: "configure",
      id: value.id,
      configuration: configuration as unknown as SurfaceHostConfiguration,
    }
  }
  return null
}

export function parseSurfaceMessage(line: string): SurfaceMessage | null {
  const value = parsed(line)
  if (!value) return null
  if (value.type === "ready") return { type: "ready" }
  if (value.type !== "result") return null
  if (typeof value.id !== "number" || !Number.isSafeInteger(value.id)) {
    return null
  }
  const status = value.status
  const error = value.error
  return {
    type: "result",
    id: value.id,
    ...(typeof status === "object" && status !== null && !Array.isArray(status)
      ? { status: status as unknown as SurfaceHostStatus }
      : {}),
    ...(typeof error === "string" ? { error } : {}),
  }
}

// Splits a byte stream into complete lines, holding any trailing partial line
// until the rest of it arrives.
export class LineAssembler {
  private pending = new Uint8Array()

  pushBytes(chunk: Uint8Array): string[] {
    const bytes = new Uint8Array(this.pending.length + chunk.length)
    bytes.set(this.pending)
    bytes.set(chunk, this.pending.length)

    const lines: string[] = []
    let start = 0
    for (let index = 0; index < bytes.length; index += 1) {
      if (bytes[index] !== 0x0a) continue
      const line = new TextDecoder().decode(bytes.subarray(start, index))
      if (line.trim().length > 0) lines.push(line)
      start = index + 1
    }
    this.pending = bytes.slice(start)
    return lines
  }

  push(chunk: string): string[] {
    return this.pushBytes(new TextEncoder().encode(chunk))
  }

  get buffered(): number {
    return this.pending.length
  }

  reset(): void {
    this.pending = new Uint8Array()
  }
}

export type SurfaceProcessState =
  | "starting"
  | "running"
  | "restarting"
  | "failed"
  | "stopped"

export interface SurfaceProcessHealth {
  readonly state: SurfaceProcessState
  readonly restarts: number
  readonly lastExitStatus: number | null
}

// Restart pacing for a crashed surfaces process.
//
// A surfaces fault that is deterministic — a bad configuration value, a
// missing output — would otherwise respawn forever, flickering the desktop and
// filling the journal. After the burst limit the process is left down and
// reported instead, which mirrors the systemd unit's own policy for the shell.
export const SURFACE_RESTART_BASE_DELAY_MS = 1_000
export const SURFACE_RESTART_MAX_DELAY_MS = 8_000
export const SURFACE_RESTART_BURST_LIMIT = 5
export const SURFACE_RESTART_BURST_WINDOW_MS = 30_000

// A surfaces process that stops answering is as broken as one that exited,
// and must not be able to hang the command that asked.
export const SURFACE_REQUEST_TIMEOUT_MS = 2_000

export function surfaceRestartDelayMs(consecutiveFailures: number): number {
  if (consecutiveFailures <= 0) return 0
  const scaled =
    SURFACE_RESTART_BASE_DELAY_MS * 2 ** (consecutiveFailures - 1)
  return Math.min(scaled, SURFACE_RESTART_MAX_DELAY_MS)
}

export interface SurfaceRestartDecision {
  readonly action: "restart" | "give-up"
  readonly delayMs: number
  /** Failure times still inside the burst window, for the next decision. */
  readonly recentFailures: readonly number[]
}

/**
 * Whether a surfaces process that just exited should be restarted.
 *
 * Only failures inside the burst window count, so the limit measures a crash
 * loop rather than a lifetime total: a process that runs for a while between
 * failures is restarted indefinitely, while one that dies immediately gives up
 * after the burst limit. Times are monotonic milliseconds.
 */
export function decideSurfaceRestart(
  previousFailures: readonly number[],
  failedAt: number,
): SurfaceRestartDecision {
  const recentFailures = [
    ...previousFailures.filter(
      (at) => failedAt - at < SURFACE_RESTART_BURST_WINDOW_MS,
    ),
    failedAt,
  ]
  if (recentFailures.length > SURFACE_RESTART_BURST_LIMIT) {
    return { action: "give-up", delayMs: 0, recentFailures }
  }
  return {
    action: "restart",
    delayMs: surfaceRestartDelayMs(recentFailures.length - 1),
    recentFailures,
  }
}
