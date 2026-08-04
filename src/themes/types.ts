import type { ColorPaletteBundle } from "../colors/types.ts"

export type ThemeVariant = "dark" | "light"

export type ApplicationThemeMode = "default" | "colors"

export interface ApplicationThemeConfig {
  readonly mode: ApplicationThemeMode
}

export interface ThemeApplicationsConfig {
  readonly ghostty: ApplicationThemeConfig
}

export interface ThemeConfig {
  readonly enabled: boolean
  readonly variant: ThemeVariant
  readonly shell: Readonly<{
    colors: boolean
    fluidGlass: boolean
  }>
  readonly applications: ThemeApplicationsConfig
}

export interface ThemeServiceConfiguration {
  readonly theme: ThemeConfig
  readonly palette: ColorPaletteBundle | null
  readonly globalFluidGlassEnabled: boolean
}

export type ThemePresentationState = "palette" | "native" | "degraded"

export type ThemeFallbackReason =
  | "theme-disabled"
  | "shell-colors-disabled"
  | "palette-unavailable"
  | null

export type ThemeTargetState =
  | "default"
  | "applied"
  | "retained"
  | "unavailable"
  | "failed"

export type ThemeTargetReloadState =
  | "not-requested"
  | "reloaded"
  | "not-running"
  | "unavailable"
  | "failed"

export type ThemeTargetFallbackReason =
  | "theme-disabled"
  | "app-default"
  | "palette-unavailable"
  | "target-unavailable"
  | "configuration-conflict"
  | "read-failed"
  | "write-failed"
  | "cleanup-failed"
  | "reload-failed"
  | null

export interface ThemeTargetStatus {
  readonly id: "ghostty"
  readonly requestedMode: ApplicationThemeMode
  readonly effectiveMode: ApplicationThemeMode
  readonly state: ThemeTargetState
  readonly detected: boolean
  readonly generationFingerprint: string | null
  readonly reload: ThemeTargetReloadState
  readonly fallbackReason: ThemeTargetFallbackReason
}

/** Complete, immutable input for one presentation process. */
export interface ThemePresentation {
  readonly state: ThemePresentationState
  readonly generation: number
  readonly generationFingerprint: string
  readonly variant: ThemeVariant
  readonly paletteId: string | null
  readonly stylesheet: string
  readonly fluidGlassEnabled: boolean
  readonly fallbackReason: ThemeFallbackReason
}

export interface ThemeServiceStatus {
  readonly state: ThemePresentationState
  readonly configured: ThemeConfig
  readonly presentation: ThemePresentation
  readonly targets: readonly ThemeTargetStatus[]
  readonly lastErrorCode: string | null
}

export const NATIVE_THEME_PRESENTATION: ThemePresentation = Object.freeze({
  state: "native" as const,
  generation: 0,
  generationFingerprint: "native:unconfigured",
  variant: "dark" as const,
  paletteId: null,
  stylesheet: "",
  fluidGlassEnabled: false,
  fallbackReason: "theme-disabled" as const,
})
