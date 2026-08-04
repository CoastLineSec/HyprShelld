import {
  Hct,
  TonalPalette,
  argbFromHex,
  hexFromArgb,
} from "@material/material-color-utilities"

import type { HexColor } from "./types.ts"

const HEX_COLOR = /^#[0-9A-F]{6}$/

export function normalizeHex(value: string): HexColor {
  const normalized = value.toUpperCase()
  if (!HEX_COLOR.test(normalized)) {
    throw new Error(`Invalid opaque sRGB color: ${value}`)
  }
  return normalized as HexColor
}

export function tonalColor(seed: HexColor, tone: number): HexColor {
  return normalizeHex(
    hexFromArgb(TonalPalette.fromInt(argbFromHex(seed)).tone(tone)),
  )
}

export function companionColor(seed: HexColor, tone: number): HexColor {
  const source = Hct.fromInt(argbFromHex(seed))
  return normalizeHex(
    hexFromArgb(
      Hct.from((source.hue + 320) % 360, source.chroma * 0.85, tone).toInt(),
    ),
  )
}

export function hctHue(color: HexColor): number {
  return Hct.fromInt(argbFromHex(color)).hue
}

function channel(value: number): number {
  const normalized = value / 255
  return normalized <= 0.04045
    ? normalized / 12.92
    : ((normalized + 0.055) / 1.055) ** 2.4
}

export function relativeLuminance(color: HexColor): number {
  const red = Number.parseInt(color.slice(1, 3), 16)
  const green = Number.parseInt(color.slice(3, 5), 16)
  const blue = Number.parseInt(color.slice(5, 7), 16)
  return 0.2126 * channel(red) + 0.7152 * channel(green) + 0.0722 * channel(blue)
}

export function contrastRatio(left: HexColor, right: HexColor): number {
  const first = relativeLuminance(left)
  const second = relativeLuminance(right)
  const lighter = Math.max(first, second)
  const darker = Math.min(first, second)
  return (lighter + 0.05) / (darker + 0.05)
}

const SOFT_DARK = normalizeHex("#1A1A1A")
const SOFT_LIGHT = normalizeHex("#ECECEC")
const BLACK = normalizeHex("#000000")
const WHITE = normalizeHex("#FFFFFF")

export function accessibleForeground(background: HexColor): HexColor {
  const candidates = [SOFT_DARK, SOFT_LIGHT, BLACK, WHITE] as const
  const acceptable = candidates.find(
    (candidate) => contrastRatio(candidate, background) >= 4.5,
  )
  if (acceptable) return acceptable
  return candidates.reduce((best, candidate) =>
    contrastRatio(candidate, background) > contrastRatio(best, background)
      ? candidate
      : best,
  )
}

export function hueDistance(left: number, right: number): number {
  const distance = Math.abs(left - right) % 360
  return Math.min(distance, 360 - distance)
}
