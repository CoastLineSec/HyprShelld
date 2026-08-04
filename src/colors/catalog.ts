import {
  accessibleForeground,
  companionColor,
  normalizeHex,
  tonalColor,
} from "./colorMath.ts"
import {
  BUILTIN_PALETTE_IDS,
  SEMANTIC_COLOR_ROLES,
  type BuiltinPaletteId,
  type ColorPaletteBundle,
  type HexColor,
  type SemanticColorScheme,
  type TerminalPalette,
} from "./types.ts"

type SchemeInput = Omit<
  SemanticColorScheme,
  | "onAccent"
  | "onAccentContainer"
  | "onSecondary"
  | "onTertiary"
  | "onCompanion"
  | "onError"
  | "onWarning"
  | "onSuccess"
  | "onInfo"
>

function scheme(input: SchemeInput): SemanticColorScheme {
  return Object.freeze({
    ...input,
    onAccent: accessibleForeground(input.accent),
    onAccentContainer: accessibleForeground(input.accentContainer),
    onSecondary: accessibleForeground(input.secondary),
    onTertiary: accessibleForeground(input.tertiary),
    onCompanion: accessibleForeground(input.companion),
    onError: accessibleForeground(input.error),
    onWarning: accessibleForeground(input.warning),
    onSuccess: accessibleForeground(input.success),
    onInfo: accessibleForeground(input.info),
  })
}

function terminal(input: SemanticColorScheme): TerminalPalette {
  return Object.freeze({
    colors: Object.freeze([
      input.canvas,
      input.error,
      input.success,
      input.warning,
      input.info,
      input.tertiary,
      input.accent,
      input.onCanvas,
      input.outlineStrong,
      input.error,
      input.success,
      input.warning,
      input.info,
      input.companion,
      input.secondary,
      input.onSurfaceOverlay,
    ]) as TerminalPalette["colors"],
  })
}

function stableSerialize(value: unknown): string {
  if (Array.isArray(value)) {
    return `[${value.map(stableSerialize).join(",")}]`
  }
  if (value && typeof value === "object") {
    return `{${Object.entries(value as Record<string, unknown>)
      .sort(([left], [right]) => left.localeCompare(right))
      .map(([key, entry]) => `${JSON.stringify(key)}:${stableSerialize(entry)}`)
      .join(",")}}`
  }
  return JSON.stringify(value)
}

function fingerprint(value: unknown): string {
  let hash = 0xcbf29ce484222325n
  for (const byte of new TextEncoder().encode(stableSerialize(value))) {
    hash ^= BigInt(byte)
    hash = BigInt.asUintN(64, hash * 0x100000001b3n)
  }
  return `fnv1a64:${hash.toString(16).padStart(16, "0")}`
}

function bundle(
  id: BuiltinPaletteId,
  displayName: string,
  provenance: ColorPaletteBundle["provenance"],
  dark: SemanticColorScheme,
  light: SemanticColorScheme,
): ColorPaletteBundle {
  const content = {
    formatVersion: 1 as const,
    paletteId: `builtin:${id}` as const,
    displayName,
    origin: "builtin" as const,
    provenance: Object.freeze({ ...provenance }),
    schemes: Object.freeze({ dark, light }),
    terminal: Object.freeze({
      dark: terminal(dark),
      light: terminal(light),
    }),
  }
  return Object.freeze({
    ...content,
    generationFingerprint: fingerprint(content),
  })
}

const BLUE_DARK = normalizeHex("#3B82F6")
const BLUE_LIGHT = normalizeHex("#1D6FE8")

const COASTLINE_DARK = scheme({
  canvas: normalizeHex("#141414"),
  onCanvas: normalizeHex("#ECECEC"),
  surface: normalizeHex("#242424"),
  onSurface: normalizeHex("#ECECEC"),
  surfaceRaised: normalizeHex("#2C2C2C"),
  onSurfaceRaised: normalizeHex("#ECECEC"),
  surfaceOverlay: normalizeHex("#343434"),
  onSurfaceOverlay: normalizeHex("#ECECEC"),
  surfaceMuted: normalizeHex("#444444"),
  onSurfaceMuted: normalizeHex("#ECECEC"),
  outline: normalizeHex("#707070"),
  outlineStrong: normalizeHex("#9A9A9A"),
  accent: tonalColor(BLUE_DARK, 70),
  accentContainer: tonalColor(BLUE_DARK, 30),
  secondary: tonalColor(normalizeHex("#A855F7"), 70),
  tertiary: tonalColor(normalizeHex("#EC4899"), 70),
  companion: companionColor(BLUE_DARK, 70),
  error: normalizeHex("#FF453A"),
  warning: normalizeHex("#FF9F0A"),
  success: normalizeHex("#30D158"),
  info: normalizeHex("#0A84FF"),
})

const COASTLINE_LIGHT = scheme({
  canvas: normalizeHex("#D0D0D0"),
  onCanvas: normalizeHex("#1A1A1A"),
  surface: normalizeHex("#E0E0E0"),
  onSurface: normalizeHex("#1A1A1A"),
  surfaceRaised: normalizeHex("#E8E8E8"),
  onSurfaceRaised: normalizeHex("#1A1A1A"),
  surfaceOverlay: normalizeHex("#F0F0F0"),
  onSurfaceOverlay: normalizeHex("#1A1A1A"),
  surfaceMuted: normalizeHex("#C0C0C0"),
  onSurfaceMuted: normalizeHex("#1A1A1A"),
  outline: normalizeHex("#676767"),
  outlineStrong: normalizeHex("#3F3F3F"),
  accent: tonalColor(BLUE_LIGHT, 40),
  accentContainer: tonalColor(BLUE_LIGHT, 90),
  secondary: tonalColor(normalizeHex("#7C3AED"), 40),
  tertiary: tonalColor(normalizeHex("#DB2777"), 40),
  companion: companionColor(BLUE_LIGHT, 40),
  error: normalizeHex("#FF3B30"),
  warning: normalizeHex("#FF9500"),
  success: normalizeHex("#34C759"),
  info: normalizeHex("#007AFF"),
})

const NORD_DARK = scheme({
  canvas: normalizeHex("#2E3440"),
  onCanvas: normalizeHex("#ECEFF4"),
  surface: normalizeHex("#3B4252"),
  onSurface: normalizeHex("#ECEFF4"),
  surfaceRaised: normalizeHex("#434C5E"),
  onSurfaceRaised: normalizeHex("#ECEFF4"),
  surfaceOverlay: normalizeHex("#4C566A"),
  onSurfaceOverlay: normalizeHex("#ECEFF4"),
  surfaceMuted: normalizeHex("#3B4252"),
  onSurfaceMuted: normalizeHex("#D8DEE9"),
  outline: normalizeHex("#81A1C1"),
  outlineStrong: normalizeHex("#D8DEE9"),
  accent: normalizeHex("#88C0D0"),
  accentContainer: normalizeHex("#5E81AC"),
  secondary: normalizeHex("#A3BE8C"),
  tertiary: normalizeHex("#B48EAD"),
  companion: normalizeHex("#8FBCBB"),
  error: normalizeHex("#BF616A"),
  warning: normalizeHex("#EBCB8B"),
  success: normalizeHex("#A3BE8C"),
  info: normalizeHex("#81A1C1"),
})

const NORD_LIGHT = scheme({
  canvas: normalizeHex("#ECEFF4"),
  onCanvas: normalizeHex("#2E3440"),
  surface: normalizeHex("#E5E9F0"),
  onSurface: normalizeHex("#2E3440"),
  surfaceRaised: normalizeHex("#D8DEE9"),
  onSurfaceRaised: normalizeHex("#2E3440"),
  surfaceOverlay: normalizeHex("#ECEFF4"),
  onSurfaceOverlay: normalizeHex("#2E3440"),
  surfaceMuted: normalizeHex("#D8DEE9"),
  onSurfaceMuted: normalizeHex("#2E3440"),
  outline: normalizeHex("#5E81AC"),
  outlineStrong: normalizeHex("#4C566A"),
  accent: normalizeHex("#5E81AC"),
  accentContainer: normalizeHex("#88C0D0"),
  secondary: normalizeHex("#A3BE8C"),
  tertiary: normalizeHex("#B48EAD"),
  companion: normalizeHex("#8FBCBB"),
  error: normalizeHex("#BF616A"),
  warning: normalizeHex("#D08770"),
  success: normalizeHex("#A3BE8C"),
  info: normalizeHex("#5E81AC"),
})

const DRACULA_DARK = scheme({
  canvas: normalizeHex("#282A36"),
  onCanvas: normalizeHex("#F8F8F2"),
  surface: normalizeHex("#44475A"),
  onSurface: normalizeHex("#F8F8F2"),
  surfaceRaised: normalizeHex("#44475A"),
  onSurfaceRaised: normalizeHex("#F8F8F2"),
  surfaceOverlay: normalizeHex("#44475A"),
  onSurfaceOverlay: normalizeHex("#F8F8F2"),
  surfaceMuted: normalizeHex("#44475A"),
  onSurfaceMuted: normalizeHex("#F8F8F2"),
  outline: normalizeHex("#8BE9FD"),
  outlineStrong: normalizeHex("#F8F8F2"),
  accent: normalizeHex("#BD93F9"),
  accentContainer: normalizeHex("#6272A4"),
  secondary: normalizeHex("#8BE9FD"),
  tertiary: normalizeHex("#FF79C6"),
  companion: normalizeHex("#50FA7B"),
  error: normalizeHex("#FF5555"),
  warning: normalizeHex("#F1FA8C"),
  success: normalizeHex("#50FA7B"),
  info: normalizeHex("#8BE9FD"),
})

const DRACULA_LIGHT = scheme({
  canvas: normalizeHex("#FFFBEB"),
  onCanvas: normalizeHex("#1F1F1F"),
  surface: normalizeHex("#CFCFDE"),
  onSurface: normalizeHex("#1F1F1F"),
  surfaceRaised: normalizeHex("#FFFBEB"),
  onSurfaceRaised: normalizeHex("#1F1F1F"),
  surfaceOverlay: normalizeHex("#FFFBEB"),
  onSurfaceOverlay: normalizeHex("#1F1F1F"),
  surfaceMuted: normalizeHex("#CFCFDE"),
  onSurfaceMuted: normalizeHex("#1F1F1F"),
  outline: normalizeHex("#6C664B"),
  outlineStrong: normalizeHex("#1F1F1F"),
  accent: normalizeHex("#644AC9"),
  accentContainer: normalizeHex("#CFCFDE"),
  secondary: normalizeHex("#036A96"),
  tertiary: normalizeHex("#A3144D"),
  companion: normalizeHex("#14710A"),
  error: normalizeHex("#CB3A2A"),
  warning: normalizeHex("#846E15"),
  success: normalizeHex("#14710A"),
  info: normalizeHex("#036A96"),
})

const CATALOG: Readonly<Record<BuiltinPaletteId, ColorPaletteBundle>> =
  Object.freeze({
    coastline: bundle(
      "coastline",
      "Coastline",
      {
        source: "HyprShelld",
        license: "GPL-3.0-or-later",
        reference: "Built-in HyprShelld palette",
      },
      COASTLINE_DARK,
      COASTLINE_LIGHT,
    ),
    nord: bundle(
      "nord",
      "Nord",
      {
        source: "Arctic Ice Studio",
        license: "MIT",
        reference: "Nord 0.2.0 swatches with HyprShelld semantic mapping",
      },
      NORD_DARK,
      NORD_LIGHT,
    ),
    dracula: bundle(
      "dracula",
      "Dracula",
      {
        source: "Dracula Theme",
        license: "MIT",
        reference: "Dracula Classic and Alucard Classic swatches",
      },
      DRACULA_DARK,
      DRACULA_LIGHT,
    ),
  })

export function builtinPalette(id: BuiltinPaletteId): ColorPaletteBundle {
  return CATALOG[id]
}

export function builtinPalettes(): readonly ColorPaletteBundle[] {
  return BUILTIN_PALETTE_IDS.map((id) => CATALOG[id])
}

export function isBuiltinPaletteId(value: unknown): value is BuiltinPaletteId {
  return typeof value === "string" &&
    (BUILTIN_PALETTE_IDS as readonly string[]).includes(value)
}

export function completeScheme(schemeValue: SemanticColorScheme): boolean {
  return SEMANTIC_COLOR_ROLES.every((role) =>
    /^#[0-9A-F]{6}$/.test(schemeValue[role])
  )
}
