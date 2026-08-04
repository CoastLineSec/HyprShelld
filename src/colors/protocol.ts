import { builtinPalette, isBuiltinPaletteId } from "./catalog.ts"
import type {
  ColorsConfig,
  ColorsServiceStatus,
  ColorsSnapshot,
} from "./types.ts"

export const COLORS_COMPONENT_ID = "colors"
export const COLORS_PROTOCOL_VERSION = 1
export const COLORS_REQUEST_TIMEOUT_MS = 2_000

export type ColorsSupervisorMessage =
  | Readonly<{
      type: "configure"
      protocolVersion: typeof COLORS_PROTOCOL_VERSION
      id: number
      configurationGeneration: number
      configuration: ColorsConfig
    }>
  | Readonly<{
      type: "status"
      protocolVersion: typeof COLORS_PROTOCOL_VERSION
      id: number
    }>
  | Readonly<{
      type: "stop"
      protocolVersion: typeof COLORS_PROTOCOL_VERSION
    }>

export type ColorsWorkerMessage =
  | Readonly<{
      type: "hello"
      protocolVersion: typeof COLORS_PROTOCOL_VERSION
      componentId: typeof COLORS_COMPONENT_ID
    }>
  | Readonly<{
      type: "result"
      protocolVersion: typeof COLORS_PROTOCOL_VERSION
      id: number
      appliedConfigurationGeneration?: number
      status?: ColorsServiceStatus
      error?: string
    }>
  | Readonly<{
      type: "palette-published"
      protocolVersion: typeof COLORS_PROTOCOL_VERSION
      status: ColorsServiceStatus
    }>

function record(value: unknown): Record<string, unknown> | null {
  return typeof value === "object" && value !== null && !Array.isArray(value)
    ? value as Record<string, unknown>
    : null
}

function parsed(line: string): Record<string, unknown> | null {
  try {
    return record(JSON.parse(line.trim()))
  } catch {
    return null
  }
}

export function parseColorsConfig(value: unknown): ColorsConfig | null {
  const configuration = record(value)
  const source = record(configuration?.source)
  if (
    !configuration ||
    Object.keys(configuration).some((key) => key !== "source") ||
    !source ||
    Object.keys(source).some((key) => key !== "kind" && key !== "id") ||
    source.kind !== "builtin" ||
    !isBuiltinPaletteId(source.id)
  ) {
    return null
  }
  return Object.freeze({
    source: Object.freeze({ kind: "builtin", id: source.id }),
  })
}

function parseSnapshot(value: unknown): ColorsSnapshot | null {
  const snapshot = record(value)
  const bundle = record(snapshot?.bundle)
  const paletteId = bundle?.paletteId
  if (
    !snapshot ||
    typeof snapshot.serviceGeneration !== "number" ||
    !Number.isSafeInteger(snapshot.serviceGeneration) ||
    snapshot.serviceGeneration < 1 ||
    typeof paletteId !== "string" ||
    !paletteId.startsWith("builtin:")
  ) {
    return null
  }
  const id = paletteId.slice("builtin:".length)
  if (!isBuiltinPaletteId(id)) return null
  const canonical = builtinPalette(id)
  if (bundle?.generationFingerprint !== canonical.generationFingerprint) {
    return null
  }
  return Object.freeze({
    serviceGeneration: snapshot.serviceGeneration,
    bundle: canonical,
  })
}

export function parseColorsStatus(value: unknown): ColorsServiceStatus | null {
  const status = record(value)
  if (!status) return null
  const sourceConfig = parseColorsConfig({ source: status.source })
  if (!sourceConfig) return null
  if (!(["published", "retained", "unavailable"] as const).includes(
    status.state as "published",
  )) return null
  const snapshot = status.snapshot === null ? null : parseSnapshot(status.snapshot)
  if (status.snapshot !== null && !snapshot) return null
  if (
    typeof status.darkValid !== "boolean" ||
    typeof status.lightValid !== "boolean" ||
    !(status.fallbackReason === null || typeof status.fallbackReason === "string") ||
    !(status.lastErrorCode === null || typeof status.lastErrorCode === "string")
  ) return null
  return Object.freeze({
    state: status.state as ColorsServiceStatus["state"],
    source: sourceConfig.source,
    snapshot,
    darkValid: status.darkValid,
    lightValid: status.lightValid,
    fallbackReason: status.fallbackReason as string | null,
    lastErrorCode: status.lastErrorCode as string | null,
  })
}

export function parseColorsSupervisorMessage(
  line: string,
): ColorsSupervisorMessage | null {
  const value = parsed(line)
  if (!value || value.protocolVersion !== COLORS_PROTOCOL_VERSION) return null
  if (value.type === "stop") {
    return { type: "stop", protocolVersion: COLORS_PROTOCOL_VERSION }
  }
  if (typeof value.id !== "number" || !Number.isSafeInteger(value.id)) return null
  if (value.type === "status") {
    return { type: "status", protocolVersion: COLORS_PROTOCOL_VERSION, id: value.id }
  }
  if (
    value.type !== "configure" ||
    typeof value.configurationGeneration !== "number" ||
    !Number.isSafeInteger(value.configurationGeneration) ||
    value.configurationGeneration < 1
  ) return null
  const configuration = parseColorsConfig(value.configuration)
  if (!configuration) return null
  return {
    type: "configure",
    protocolVersion: COLORS_PROTOCOL_VERSION,
    id: value.id,
    configurationGeneration: value.configurationGeneration,
    configuration,
  }
}

export function parseColorsWorkerMessage(
  line: string,
): ColorsWorkerMessage | null {
  const value = parsed(line)
  if (!value || value.protocolVersion !== COLORS_PROTOCOL_VERSION) return null
  if (value.type === "hello" && value.componentId === COLORS_COMPONENT_ID) {
    return {
      type: "hello",
      protocolVersion: COLORS_PROTOCOL_VERSION,
      componentId: COLORS_COMPONENT_ID,
    }
  }
  if (value.type === "palette-published") {
    const status = parseColorsStatus(value.status)
    return status
      ? { type: "palette-published", protocolVersion: COLORS_PROTOCOL_VERSION, status }
      : null
  }
  if (
    value.type !== "result" ||
    typeof value.id !== "number" ||
    !Number.isSafeInteger(value.id)
  ) return null
  const generation = value.appliedConfigurationGeneration
  if (
    generation !== undefined &&
    (typeof generation !== "number" || !Number.isSafeInteger(generation) || generation < 1)
  ) return null
  const status = value.status === undefined ? undefined : parseColorsStatus(value.status)
  if (value.status !== undefined && !status) return null
  return {
    type: "result",
    protocolVersion: COLORS_PROTOCOL_VERSION,
    id: value.id,
    ...(typeof generation === "number"
      ? { appliedConfigurationGeneration: generation }
      : {}),
    ...(status ? { status } : {}),
    ...(typeof value.error === "string" ? { error: value.error } : {}),
  }
}

export function encodeColorsMessage(
  message: ColorsSupervisorMessage | ColorsWorkerMessage,
): string {
  return `${JSON.stringify(message)}\n`
}
