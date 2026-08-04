import { builtinPalette, isBuiltinPaletteId } from "../colors/catalog.ts"
import type { ColorPaletteBundle } from "../colors/types.ts"
import type {
  ThemeConfig,
  ThemePresentation,
  ThemeServiceConfiguration,
  ThemeServiceStatus,
  ThemeTargetStatus,
  ThemeVariant,
} from "./types.ts"

export const THEME_COMPONENT_ID = "themes"
export const THEME_PROTOCOL_VERSION = 2
export const THEME_REQUEST_TIMEOUT_MS = 6_000

export type ThemeSupervisorMessage =
  | Readonly<{
      type: "configure"
      protocolVersion: typeof THEME_PROTOCOL_VERSION
      id: number
      configurationGeneration: number
      configuration: ThemeServiceConfiguration
    }>
  | Readonly<{
      type: "status"
      protocolVersion: typeof THEME_PROTOCOL_VERSION
      id: number
    }>
  | Readonly<{
      type: "stop"
      protocolVersion: typeof THEME_PROTOCOL_VERSION
    }>

export type ThemeWorkerMessage =
  | Readonly<{
      type: "hello"
      protocolVersion: typeof THEME_PROTOCOL_VERSION
      componentId: typeof THEME_COMPONENT_ID
    }>
  | Readonly<{
      type: "result"
      protocolVersion: typeof THEME_PROTOCOL_VERSION
      id: number
      appliedConfigurationGeneration?: number
      status?: ThemeServiceStatus
      error?: string
    }>
  | Readonly<{
      type: "theme-published"
      protocolVersion: typeof THEME_PROTOCOL_VERSION
      status: ThemeServiceStatus
    }>

function record(value: unknown): Record<string, unknown> | null {
  return typeof value === "object" && value !== null && !Array.isArray(value)
    ? value as Record<string, unknown>
    : null
}

function exactKeys(
  value: Record<string, unknown>,
  allowed: readonly string[],
): boolean {
  return Object.keys(value).every((key) => allowed.includes(key))
}

function parsed(line: string): Record<string, unknown> | null {
  try {
    return record(JSON.parse(line.trim()))
  } catch {
    return null
  }
}

export function parseThemeConfig(value: unknown): ThemeConfig | null {
  const theme = record(value)
  const shell = record(theme?.shell)
  const applications = record(theme?.applications)
  const ghostty = record(applications?.ghostty)
  if (
    !theme ||
    !exactKeys(theme, ["enabled", "variant", "shell", "applications"]) ||
    typeof theme.enabled !== "boolean" ||
    (theme.variant !== "dark" && theme.variant !== "light") ||
    !shell || !exactKeys(shell, ["colors", "fluidGlass"]) ||
    typeof shell.colors !== "boolean" ||
    typeof shell.fluidGlass !== "boolean" ||
    !applications || !exactKeys(applications, ["ghostty"]) ||
    !ghostty || !exactKeys(ghostty, ["mode"]) ||
    (ghostty.mode !== "default" && ghostty.mode !== "colors")
  ) return null
  return Object.freeze({
    enabled: theme.enabled,
    variant: theme.variant,
    shell: Object.freeze({
      colors: shell.colors,
      fluidGlass: shell.fluidGlass,
    }),
    applications: Object.freeze({
      ghostty: Object.freeze({ mode: ghostty.mode }),
    }),
  })
}

function parsePalette(value: unknown): ColorPaletteBundle | null | undefined {
  if (value === null) return null
  const palette = record(value)
  if (!palette || typeof palette.paletteId !== "string") return undefined
  if (!palette.paletteId.startsWith("builtin:")) return undefined
  const id = palette.paletteId.slice("builtin:".length)
  if (!isBuiltinPaletteId(id)) return undefined
  const canonical = builtinPalette(id)
  return palette.generationFingerprint === canonical.generationFingerprint
    ? canonical
    : undefined
}

export function parseThemeServiceConfiguration(
  value: unknown,
): ThemeServiceConfiguration | null {
  const configuration = record(value)
  if (
    !configuration ||
    !exactKeys(configuration, ["theme", "palette", "globalFluidGlassEnabled"])
  ) return null
  const theme = parseThemeConfig(configuration.theme)
  const palette = parsePalette(configuration.palette)
  if (
    !theme || palette === undefined ||
    typeof configuration.globalFluidGlassEnabled !== "boolean"
  ) return null
  return Object.freeze({
    theme,
    palette,
    globalFluidGlassEnabled: configuration.globalFluidGlassEnabled,
  })
}

function parsePresentation(value: unknown): ThemePresentation | null {
  const presentation = record(value)
  if (
    !presentation ||
    !exactKeys(presentation, [
      "state",
      "generation",
      "generationFingerprint",
      "variant",
      "paletteId",
      "stylesheet",
      "fluidGlassEnabled",
      "fallbackReason",
    ]) ||
    !(["palette", "native", "degraded"] as const).includes(
      presentation.state as "palette",
    ) ||
    typeof presentation.generation !== "number" ||
    !Number.isSafeInteger(presentation.generation) ||
    presentation.generation < 1 ||
    typeof presentation.generationFingerprint !== "string" ||
    (presentation.variant !== "dark" && presentation.variant !== "light") ||
    !(presentation.paletteId === null || typeof presentation.paletteId === "string") ||
    typeof presentation.stylesheet !== "string" ||
    typeof presentation.fluidGlassEnabled !== "boolean" ||
    !([null, "theme-disabled", "shell-colors-disabled", "palette-unavailable"] as const)
      .includes(presentation.fallbackReason as null)
  ) return null
  return Object.freeze({
    state: presentation.state as ThemePresentation["state"],
    generation: presentation.generation,
    generationFingerprint: presentation.generationFingerprint,
    variant: presentation.variant as ThemeVariant,
    paletteId: presentation.paletteId as string | null,
    stylesheet: presentation.stylesheet,
    fluidGlassEnabled: presentation.fluidGlassEnabled,
    fallbackReason: presentation.fallbackReason as ThemePresentation["fallbackReason"],
  })
}

function parseTargetStatus(value: unknown): ThemeTargetStatus | null {
  const target = record(value)
  if (
    !target || !exactKeys(target, [
      "id",
      "requestedMode",
      "effectiveMode",
      "state",
      "detected",
      "generationFingerprint",
      "reload",
      "fallbackReason",
    ]) ||
    target.id !== "ghostty" ||
    !(target.requestedMode === "default" || target.requestedMode === "colors") ||
    !(target.effectiveMode === "default" || target.effectiveMode === "colors") ||
    !(["default", "applied", "retained", "unavailable", "failed"] as const)
      .includes(target.state as "default") ||
    typeof target.detected !== "boolean" ||
    !(target.generationFingerprint === null ||
      typeof target.generationFingerprint === "string") ||
    !(["not-requested", "reloaded", "not-running", "unavailable", "failed"] as const)
      .includes(target.reload as "not-requested") ||
    !([
      null,
      "theme-disabled",
      "app-default",
      "palette-unavailable",
      "target-unavailable",
      "configuration-conflict",
      "read-failed",
      "write-failed",
      "cleanup-failed",
      "reload-failed",
    ] as const).includes(target.fallbackReason as null)
  ) return null
  return Object.freeze({
    id: "ghostty" as const,
    requestedMode: target.requestedMode as ThemeTargetStatus["requestedMode"],
    effectiveMode: target.effectiveMode as ThemeTargetStatus["effectiveMode"],
    state: target.state as ThemeTargetStatus["state"],
    detected: target.detected,
    generationFingerprint: target.generationFingerprint as string | null,
    reload: target.reload as ThemeTargetStatus["reload"],
    fallbackReason: target.fallbackReason as ThemeTargetStatus["fallbackReason"],
  })
}

export function parseThemeStatus(value: unknown): ThemeServiceStatus | null {
  const status = record(value)
  if (!status || !exactKeys(status, [
    "state",
    "configured",
    "presentation",
    "targets",
    "lastErrorCode",
  ])) {
    return null
  }
  const configured = parseThemeConfig(status.configured)
  const presentation = parsePresentation(status.presentation)
  const targets = Array.isArray(status.targets)
    ? status.targets.map(parseTargetStatus)
    : null
  if (
    !configured || !presentation ||
    !targets || targets.some((target) => target === null) ||
    status.state !== presentation.state ||
    !(status.lastErrorCode === null || typeof status.lastErrorCode === "string")
  ) return null
  return Object.freeze({
    state: presentation.state,
    configured,
    presentation,
    targets: Object.freeze(targets as ThemeTargetStatus[]),
    lastErrorCode: status.lastErrorCode as string | null,
  })
}

export function parseThemeSupervisorMessage(
  line: string,
): ThemeSupervisorMessage | null {
  const value = parsed(line)
  if (!value || value.protocolVersion !== THEME_PROTOCOL_VERSION) return null
  if (value.type === "stop") {
    if (!exactKeys(value, ["type", "protocolVersion"])) return null
    return { type: "stop", protocolVersion: THEME_PROTOCOL_VERSION }
  }
  if (typeof value.id !== "number" || !Number.isSafeInteger(value.id)) return null
  if (value.type === "status") {
    if (!exactKeys(value, ["type", "protocolVersion", "id"])) return null
    return { type: "status", protocolVersion: THEME_PROTOCOL_VERSION, id: value.id }
  }
  if (
    value.type !== "configure" ||
    typeof value.configurationGeneration !== "number" ||
    !Number.isSafeInteger(value.configurationGeneration) ||
    value.configurationGeneration < 1
  ) return null
  if (!exactKeys(value, [
    "type",
    "protocolVersion",
    "id",
    "configurationGeneration",
    "configuration",
  ])) return null
  const configuration = parseThemeServiceConfiguration(value.configuration)
  return configuration
    ? {
        type: "configure",
        protocolVersion: THEME_PROTOCOL_VERSION,
        id: value.id,
        configurationGeneration: value.configurationGeneration,
        configuration,
      }
    : null
}

export function parseThemeWorkerMessage(line: string): ThemeWorkerMessage | null {
  const value = parsed(line)
  if (!value || value.protocolVersion !== THEME_PROTOCOL_VERSION) return null
  if (value.type === "hello" && value.componentId === THEME_COMPONENT_ID) {
    if (!exactKeys(value, ["type", "protocolVersion", "componentId"])) return null
    return {
      type: "hello",
      protocolVersion: THEME_PROTOCOL_VERSION,
      componentId: THEME_COMPONENT_ID,
    }
  }
  if (value.type === "theme-published") {
    if (!exactKeys(value, ["type", "protocolVersion", "status"])) return null
    const status = parseThemeStatus(value.status)
    return status
      ? { type: "theme-published", protocolVersion: THEME_PROTOCOL_VERSION, status }
      : null
  }
  if (
    value.type !== "result" ||
    typeof value.id !== "number" || !Number.isSafeInteger(value.id)
  ) return null
  if (!exactKeys(value, [
    "type",
    "protocolVersion",
    "id",
    "appliedConfigurationGeneration",
    "status",
    "error",
  ])) return null
  const generation = value.appliedConfigurationGeneration
  if (
    generation !== undefined &&
    (typeof generation !== "number" || !Number.isSafeInteger(generation) || generation < 1)
  ) return null
  const status = value.status === undefined ? undefined : parseThemeStatus(value.status)
  if (value.status !== undefined && !status) return null
  return {
    type: "result",
    protocolVersion: THEME_PROTOCOL_VERSION,
    id: value.id,
    ...(typeof generation === "number"
      ? { appliedConfigurationGeneration: generation }
      : {}),
    ...(status ? { status } : {}),
    ...(typeof value.error === "string" ? { error: value.error } : {}),
  }
}

export function encodeThemeMessage(
  message: ThemeSupervisorMessage | ThemeWorkerMessage,
): string {
  return `${JSON.stringify(message)}\n`
}
