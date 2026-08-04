import { contrastRatio, hueDistance, hctHue } from "./colorMath.ts"
import { completeScheme } from "./catalog.ts"
import type {
  ColorPaletteBundle,
  SemanticColorRole,
  SemanticColorScheme,
} from "./types.ts"

const TEXT_PAIRS: readonly [SemanticColorRole, SemanticColorRole][] = [
  ["canvas", "onCanvas"],
  ["surface", "onSurface"],
  ["surfaceRaised", "onSurfaceRaised"],
  ["surfaceOverlay", "onSurfaceOverlay"],
  ["surfaceMuted", "onSurfaceMuted"],
  ["accent", "onAccent"],
  ["accentContainer", "onAccentContainer"],
  ["secondary", "onSecondary"],
  ["tertiary", "onTertiary"],
  ["companion", "onCompanion"],
  ["error", "onError"],
  ["warning", "onWarning"],
  ["success", "onSuccess"],
  ["info", "onInfo"],
]

export interface SchemeValidation {
  readonly valid: boolean
  readonly failures: readonly string[]
}

export function validateScheme(value: SemanticColorScheme): SchemeValidation {
  const failures: string[] = []
  if (!completeScheme(value)) failures.push("incomplete-scheme")
  for (const [background, foreground] of TEXT_PAIRS) {
    if (contrastRatio(value[background], value[foreground]) < 4.5) {
      failures.push(`contrast:${background}:${foreground}`)
    }
  }
  for (const role of ["outline", "outlineStrong"] as const) {
    if (contrastRatio(value.surface, value[role]) < 3) {
      failures.push(`boundary:surface:${role}`)
    }
  }
  return Object.freeze({
    valid: failures.length === 0,
    failures: Object.freeze(failures),
  })
}

export function validateBundle(bundle: ColorPaletteBundle): Readonly<{
  dark: SchemeValidation
  light: SchemeValidation
}> {
  return Object.freeze({
    dark: validateScheme(bundle.schemes.dark),
    light: validateScheme(bundle.schemes.light),
  })
}

export function companionHueDistance(scheme: SemanticColorScheme): number {
  return hueDistance(hctHue(scheme.accent), hctHue(scheme.companion))
}
