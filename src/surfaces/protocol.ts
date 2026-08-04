import type { SurfaceHostConfiguration, SurfaceHostStatus } from "./SurfaceHost.ts"

export const SURFACE_COMPONENT_ID = "dash"
export const COMPONENT_PROTOCOL_VERSION = 1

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
      readonly protocolVersion: typeof COMPONENT_PROTOCOL_VERSION
      readonly id: number
      readonly configurationGeneration: number
      readonly configuration: SurfaceHostConfiguration
    }
  | {
      readonly type: "status"
      readonly protocolVersion: typeof COMPONENT_PROTOCOL_VERSION
      readonly id: number
    }
  | {
      readonly type: "stop"
      readonly protocolVersion: typeof COMPONENT_PROTOCOL_VERSION
    }

export type SurfaceMessage =
  | {
      readonly type: "hello"
      readonly protocolVersion: typeof COMPONENT_PROTOCOL_VERSION
      readonly componentId: typeof SURFACE_COMPONENT_ID
    }
  | {
      readonly type: "result"
      readonly protocolVersion: typeof COMPONENT_PROTOCOL_VERSION
      readonly id: number
      readonly appliedConfigurationGeneration?: number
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
  if (value.protocolVersion !== COMPONENT_PROTOCOL_VERSION) return null
  if (value.type === "stop") {
    return { type: "stop", protocolVersion: COMPONENT_PROTOCOL_VERSION }
  }
  if (typeof value.id !== "number" || !Number.isSafeInteger(value.id)) {
    return null
  }
  if (value.type === "status") {
    return {
      type: "status",
      protocolVersion: COMPONENT_PROTOCOL_VERSION,
      id: value.id,
    }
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
      candidate.animations === null ||
      typeof candidate.theme !== "object" ||
      candidate.theme === null ||
      typeof value.configurationGeneration !== "number" ||
      !Number.isSafeInteger(value.configurationGeneration) ||
      value.configurationGeneration < 1
    ) {
      return null
    }
    return {
      type: "configure",
      protocolVersion: COMPONENT_PROTOCOL_VERSION,
      id: value.id,
      configurationGeneration: value.configurationGeneration,
      configuration: configuration as unknown as SurfaceHostConfiguration,
    }
  }
  return null
}

export function parseSurfaceMessage(line: string): SurfaceMessage | null {
  const value = parsed(line)
  if (!value) return null
  if (value.protocolVersion !== COMPONENT_PROTOCOL_VERSION) return null
  if (
    value.type === "hello" &&
    value.componentId === SURFACE_COMPONENT_ID
  ) {
    return {
      type: "hello",
      protocolVersion: COMPONENT_PROTOCOL_VERSION,
      componentId: SURFACE_COMPONENT_ID,
    }
  }
  if (value.type !== "result") return null
  if (typeof value.id !== "number" || !Number.isSafeInteger(value.id)) {
    return null
  }
  const status = value.status
  const error = value.error
  const appliedConfigurationGeneration = value.appliedConfigurationGeneration
  if (
    appliedConfigurationGeneration !== undefined &&
    (typeof appliedConfigurationGeneration !== "number" ||
      !Number.isSafeInteger(appliedConfigurationGeneration) ||
      appliedConfigurationGeneration < 1)
  ) {
    return null
  }
  return {
    type: "result",
    protocolVersion: COMPONENT_PROTOCOL_VERSION,
    id: value.id,
    ...(typeof appliedConfigurationGeneration === "number"
      ? { appliedConfigurationGeneration }
      : {}),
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

// A surfaces process that stops answering is as broken as one that exited,
// and must not be able to hang the command that asked.
export const SURFACE_REQUEST_TIMEOUT_MS = 2_000
