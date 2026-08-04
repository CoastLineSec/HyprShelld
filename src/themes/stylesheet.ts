import type { SemanticColorScheme } from "../colors/types.ts"

function rgba(hex: string, alpha: number): string {
  const value = hex.slice(1)
  const channels = [0, 2, 4].map((offset) =>
    Number.parseInt(value.slice(offset, offset + 2), 16)
  )
  return `rgba(${channels[0]}, ${channels[1]}, ${channels[2]}, ${alpha})`
}

function stableFingerprint(value: string): string {
  let hash = 0xcbf29ce484222325n
  for (const byte of new TextEncoder().encode(value)) {
    hash ^= BigInt(byte)
    hash = BigInt.asUintN(64, hash * 0x100000001b3n)
  }
  return `fnv1a64:${hash.toString(16).padStart(16, "0")}`
}

/** Maps semantic palette roles to shell appearance without owning geometry. */
export function shellStylesheet(colors: SemanticColorScheme): string {
  return `
window.hyprshelld-bar-window {
  color: ${colors.onSurface};
}

.hyprshelld-bar-surface {
  border-color: ${rgba(colors.outlineStrong, 0.34)};
  background-color: ${rgba(colors.surfaceOverlay, 0.88)};
  box-shadow:
    inset 0 1px ${rgba(colors.onSurfaceOverlay, 0.16)},
    0 8px 28px ${rgba(colors.canvas, 0.42)};
}

.hyprshelld-bar-surface.hyprshelld-bar-glass {
  color: ${colors.onSurfaceOverlay};
  background-color: transparent;
  border-color: transparent;
  box-shadow: none;
}

.hyprshelld-bar-clock {
  color: ${rgba(colors.onSurface, 0.92)};
}

.hyprshelld-bar-vertical .hyprshelld-bar-workspace-name,
.hyprshelld-bar-vertical .hyprshelld-bar-clock-date,
.hyprshelld-bar-vertical .hyprshelld-bar-clock-period {
  color: ${rgba(colors.onSurfaceMuted, 0.82)};
}

.hyprshelld-bar-unavailable {
  color: ${rgba(colors.onSurfaceMuted, 0.62)};
}
`.trim()
}

export function themeFingerprint(parts: readonly string[]): string {
  return stableFingerprint(parts.join("\u0000"))
}
