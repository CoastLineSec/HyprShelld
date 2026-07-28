/**
 * Veil tint resolution, ported from the Quickshell reference implementation
 * (`LegacyHyprGlassShell/quickshell/Services/HyprGlassService.qml:166-237`).
 *
 * The renderer's veil is a luminance compression toward a target midtone:
 * `newLuma = mix(backgroundCurve, luma(tintColor), tintStrength)`. The tint
 * colour is therefore not decoration — its luminance *is* the material's
 * brightness. A near-white tint produces a white panel no matter what the
 * other parameters say.
 *
 * The reference derives the veil from the glass level along a calibrated
 * three-stop ramp and keeps it hue-neutral, so `tintChroma` (the colour's
 * deviation from its own luma) is zero and only the luminance model applies.
 * A custom accent is luma-normalised to the neutral stop before being sent,
 * which lets the colour ride in without moving the calibrated brightness.
 */

/** Relative luminance weights used by the renderer's veil model. */
const LUMA_R = 0.299
const LUMA_G = 0.587
const LUMA_B = 0.114

/** Calibrated neutral veil stops: level 0 / 0.5 / 1. */
const DARK_STOPS = ["#1F1F1F", "#383838", "#2E2E2E"] as const
const LIGHT_STOPS = ["#F2F2F2", "#FAFAFA", "#FFFFFF"] as const

export interface Rgb {
  readonly red: number
  readonly green: number
  readonly blue: number
}

function clampUnit(value: number): number {
  if (!Number.isFinite(value)) return 0
  return Math.min(1, Math.max(0, value))
}

function channel(value: number): string {
  const byte = Math.max(0, Math.min(255, Math.round(value * 255)))
  return byte.toString(16).padStart(2, "0")
}

/** Parses `#RRGGBB` into unit-range channels. Returns null when malformed. */
export function parseHexColor(value: string): Rgb | null {
  if (!/^#[0-9A-Fa-f]{6}$/.test(value)) return null
  return {
    red: Number.parseInt(value.slice(1, 3), 16) / 255,
    green: Number.parseInt(value.slice(3, 5), 16) / 255,
    blue: Number.parseInt(value.slice(5, 7), 16) / 255,
  }
}

export function formatHexColor(color: Rgb): string {
  return (
    "#" +
    channel(color.red) +
    channel(color.green) +
    channel(color.blue)
  ).toUpperCase()
}

export function luminance(color: Rgb): number {
  return LUMA_R * color.red + LUMA_G * color.green + LUMA_B * color.blue
}

function lerpColor(from: Rgb, to: Rgb, amount: number): Rgb {
  const t = clampUnit(amount)
  return {
    red: from.red + (to.red - from.red) * t,
    green: from.green + (to.green - from.green) * t,
    blue: from.blue + (to.blue - from.blue) * t,
  }
}

/**
 * Piecewise interpolation across three calibrated stops (0 = low, 0.5 = mid,
 * 1 = high). Mirrors both the reference shell's `_stop3Color` and the
 * renderer's own `threeStop`, so client and compositor agree on the curve.
 */
export function threeStopColor(
  low: string,
  middle: string,
  high: string,
  position: number,
): string {
  const a = parseHexColor(low)
  const b = parseHexColor(middle)
  const c = parseHexColor(high)
  if (!a || !b || !c) return "#000000"
  const x = clampUnit(position)
  const blended =
    x < 0.5 ? lerpColor(a, b, x / 0.5) : lerpColor(b, c, (x - 0.5) / 0.5)
  return formatHexColor(blended)
}

/**
 * The calibrated neutral veil for a glass level. Hue-neutral by construction:
 * every stop is a grey, so the renderer's `tintChroma` term vanishes and the
 * material's colour comes entirely from the backdrop showing through.
 */
export function neutralVeilTint(
  glassLevel: number,
  lightMode: boolean,
): string {
  const stops = lightMode ? LIGHT_STOPS : DARK_STOPS
  return threeStopColor(stops[0], stops[1], stops[2], glassLevel)
}

/**
 * Applies an accent's chroma to the neutral veil without changing the veil's
 * calibrated luminance. Sending a raw accent instead would move the brightness
 * the calibration depends on — that is exactly how a light accent turns the
 * surface white.
 *
 * The reference does this as a plain additive shift
 * (`channel = accentChroma + neutralLuma`), which is exact only while every
 * channel stays in range. A saturated accent against a dark neutral pushes a
 * channel below zero, and clamping it there silently *raises* the result's
 * luminance — the one thing this function exists to prevent.
 *
 * So the chroma is scaled by the largest factor that keeps all three channels
 * representable. Because a chroma vector has zero luminance by construction,
 * scaling it cannot move the result's luminance at all: the output lands on
 * the neutral's luminance for any factor, and simply desaturates instead of
 * drifting brighter. Accents that never clamp are unaffected.
 */
export function stainedVeilTint(
  accent: string,
  glassLevel: number,
  lightMode: boolean,
): string {
  const parsedAccent = parseHexColor(accent)
  if (!parsedAccent) return neutralVeilTint(glassLevel, lightMode)
  const neutral = parseHexColor(neutralVeilTint(glassLevel, lightMode))
  if (!neutral) return neutralVeilTint(glassLevel, lightMode)

  const target = luminance(neutral)
  const accentLuma = luminance(parsedAccent)
  const chroma = [
    parsedAccent.red - accentLuma,
    parsedAccent.green - accentLuma,
    parsedAccent.blue - accentLuma,
  ]

  let scale = 1
  for (const component of chroma) {
    if (component > 0) {
      scale = Math.min(scale, (1 - target) / component)
    } else if (component < 0) {
      scale = Math.min(scale, -target / component)
    }
  }
  scale = Math.max(0, Math.min(1, scale))

  return formatHexColor({
    red: clampUnit(target + chroma[0] * scale),
    green: clampUnit(target + chroma[1] * scale),
    blue: clampUnit(target + chroma[2] * scale),
  })
}

/**
 * Resolves the veil colour to send for a material.
 *
 * `tintColor: null` selects the calibrated neutral. A configured accent is
 * luma-normalised against that same neutral, so switching a tint on never
 * changes how bright the glass reads.
 */
export function resolveVeilTint(options: {
  readonly glassLevel: number
  readonly lightMode: boolean
  readonly tintColor: string | null
}): string {
  const { glassLevel, lightMode, tintColor } = options
  if (tintColor === null) {
    return neutralVeilTint(glassLevel, lightMode)
  }
  return stainedVeilTint(tintColor, glassLevel, lightMode)
}
