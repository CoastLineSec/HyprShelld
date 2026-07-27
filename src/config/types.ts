import type { DiagnosticLevel } from "../diagnostics/DiagnosticService.ts"

export const CURRENT_CONFIG_VERSION = 1

export interface FluidGlassMaterialConfig {
  readonly glassLevel: number
  readonly tintEnabled: boolean
  readonly tintColor: string
}

export interface FluidGlassConfig {
  readonly enabled: boolean
  readonly material: FluidGlassMaterialConfig
}

export interface HgsConfig {
  readonly version: typeof CURRENT_CONFIG_VERSION
  readonly diagnostics: Readonly<{
    level: DiagnosticLevel
  }>
  readonly fluidGlass: FluidGlassConfig
}

export type ConfigDiagnosticSeverity = "info" | "warning" | "error"

export interface ConfigDiagnostic {
  readonly severity: ConfigDiagnosticSeverity
  readonly code: string
  readonly path: string
  readonly message: string
}

export type ConfigValidity =
  | "defaults"
  | "valid"
  | "recovered"
  | "invalid"
  | "unsupported"

export interface ConfigLoadResult {
  readonly path: string
  readonly validity: ConfigValidity
  readonly effective: HgsConfig
  readonly diagnostics: readonly ConfigDiagnostic[]
  readonly rawText: string | null
  readonly parsed: Readonly<Record<string, unknown>> | null
}

export type ConfigReadResult =
  | Readonly<{ status: "found"; content: string }>
  | Readonly<{ status: "missing" }>
  | Readonly<{ status: "error"; message: string }>

export interface ConfigFileSystem {
  readText(path: string): Promise<ConfigReadResult>
}
