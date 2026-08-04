export const BUILTIN_PALETTE_IDS = [
  "coastline",
  "nord",
  "dracula",
] as const

export type BuiltinPaletteId = (typeof BUILTIN_PALETTE_IDS)[number]

export interface BuiltinColorSource {
  readonly kind: "builtin"
  readonly id: BuiltinPaletteId
}

export interface ColorsConfig {
  readonly source: BuiltinColorSource
}

export const SEMANTIC_COLOR_ROLES = [
  "canvas",
  "onCanvas",
  "surface",
  "onSurface",
  "surfaceRaised",
  "onSurfaceRaised",
  "surfaceOverlay",
  "onSurfaceOverlay",
  "surfaceMuted",
  "onSurfaceMuted",
  "outline",
  "outlineStrong",
  "accent",
  "onAccent",
  "accentContainer",
  "onAccentContainer",
  "secondary",
  "onSecondary",
  "tertiary",
  "onTertiary",
  "companion",
  "onCompanion",
  "error",
  "onError",
  "warning",
  "onWarning",
  "success",
  "onSuccess",
  "info",
  "onInfo",
] as const

export type SemanticColorRole = (typeof SEMANTIC_COLOR_ROLES)[number]
export type HexColor = `#${string}`
export type SemanticColorScheme = Readonly<Record<SemanticColorRole, HexColor>>

export interface TerminalPalette {
  readonly colors: readonly [
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
    HexColor,
  ]
}

export interface PaletteProvenance {
  readonly source: string
  readonly license: string
  readonly reference: string
}

export interface ColorPaletteBundle {
  readonly formatVersion: 1
  readonly paletteId: `builtin:${BuiltinPaletteId}`
  readonly displayName: string
  readonly origin: "builtin"
  readonly generationFingerprint: string
  readonly provenance: PaletteProvenance
  readonly schemes: Readonly<{
    dark: SemanticColorScheme
    light: SemanticColorScheme
  }>
  readonly terminal: Readonly<{
    dark: TerminalPalette
    light: TerminalPalette
  }>
}

export interface ColorsSnapshot {
  readonly serviceGeneration: number
  readonly bundle: ColorPaletteBundle
}

export interface ColorsServiceStatus {
  readonly state: "published" | "retained" | "unavailable"
  readonly source: BuiltinColorSource
  readonly snapshot: ColorsSnapshot | null
  readonly darkValid: boolean
  readonly lightValid: boolean
  readonly fallbackReason: string | null
  readonly lastErrorCode: string | null
}
