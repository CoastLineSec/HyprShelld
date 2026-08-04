import type { ColorPaletteBundle } from "../colors/types.ts"

export type ThemeVariant = "dark" | "light"

export interface ThemeConfig {
  readonly enabled: boolean
  readonly variant: ThemeVariant
  readonly shell: Readonly<{
    colors: boolean
    fluidGlass: boolean
  }>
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
