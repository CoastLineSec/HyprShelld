import type { DiagnosticLevel } from "../diagnostics/DiagnosticService.ts"
import type { DashPanelCollection } from "../dash/types.ts"
import type { ColorsConfig } from "../colors/types.ts"
import type { ThemeConfig } from "../themes/types.ts"

export const CURRENT_CONFIG_VERSION = 2

/**
 * The Fluid Glass material vocabulary, matching the renderer's own model.
 *
 * `blurLevel` and `tintLevel` are optional refinements of `glassLevel`: null
 * means "derive from the glass level", which is what the reference calls the
 * Frosted preset. Setting them decouples frost from tint.
 *
 * `tintColor` is the veil colour, and the veil is a luminance compression —
 * its brightness is the material's brightness. Null selects the calibrated
 * neutral for the current mode; an accent is luma-normalised against that
 * neutral before being sent. See `services/fluidglass/materialTint.ts`.
 */
export interface FluidGlassMaterialConfig {
  readonly glassLevel: number
  readonly blurLevel: number | null
  readonly tintLevel: number | null
  readonly lightMode: boolean
  readonly tintColor: string | null
  readonly refraction: number
  readonly rimBand: number
  readonly bevel: number
  readonly rimWidth: number
  readonly highlight: number
  readonly shadow: number
  readonly lightAngle: number
  readonly specular: number
  readonly chroma: number
  readonly edgeDepth: number
  readonly lens: number
  readonly lensBand: number
  readonly gloss: number
}

export interface FluidGlassConfig {
  readonly enabled: boolean
  readonly material: FluidGlassMaterialConfig
}

/**
 * One knob for every motion the Dash Panels make.
 *
 * `durationMs` expresses speed as a duration because that is the unit both
 * consumers speak: the compositor's animation trees take deciseconds, and the
 * shell's own geometry morph takes milliseconds. Disabling drops every panel
 * straight into place.
 */
export interface AnimationsConfig {
  readonly enabled: boolean
  readonly durationMs: number
}

export const MIN_ANIMATION_DURATION_MS = 100
export const MAX_ANIMATION_DURATION_MS = 1000

export interface HyprShelldConfig {
  readonly version: typeof CURRENT_CONFIG_VERSION
  readonly diagnostics: Readonly<{
    level: DiagnosticLevel
  }>
  readonly colors: ColorsConfig
  readonly theme: ThemeConfig
  readonly fluidGlass: FluidGlassConfig
  readonly dashPanels: DashPanelCollection
  readonly animations: AnimationsConfig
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
  | "migrated"
  | "recovered"
  | "invalid"
  | "unsupported"

export interface ConfigLoadResult {
  readonly path: string
  readonly validity: ConfigValidity
  readonly effective: HyprShelldConfig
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

export type ConfigWriteResult =
  | Readonly<{ status: "written" }>
  | Readonly<{ status: "error"; message: string }>

/**
 * A file system that can also replace the configuration file.
 *
 * `writeTextAtomically` must leave either the previous content or the new
 * content in place; a reader must never observe a partially written file.
 * `ConfigService` needs only `ConfigFileSystem`, so the shell's read path is
 * unaffected by write support.
 */
export interface WritableConfigFileSystem extends ConfigFileSystem {
  writeTextAtomically(path: string, content: string): Promise<ConfigWriteResult>
}
