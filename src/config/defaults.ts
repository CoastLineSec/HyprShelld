import {
  CURRENT_CONFIG_VERSION,
  type HyprShelldConfig,
} from "./types.ts"
import { DEFAULT_DASH_PANEL_COLLECTION } from "../dash/types.ts"

/**
 * Material defaults reproduce the Quickshell reference's calibrated look.
 *
 * Most values match the renderer's own defaults, which were themselves seeded
 * from that calibration. Three were tuned away from the renderer default in
 * the reference deployment and are carried here so the two shells agree:
 * `highlight` (0.10 -> 0.18), `shadow` (0.10 -> 0.07), `edgeDepth`
 * (0.14 -> 0.10).
 *
 * `tintColor: null` selects the calibrated neutral veil for the current mode
 * rather than a fixed colour. This matters more than it looks: the veil is a
 * luminance compression, so a hardcoded light tint makes the surface read as
 * a bright panel regardless of every other parameter.
 */
export const DEFAULT_CONFIG: HyprShelldConfig = Object.freeze({
  version: CURRENT_CONFIG_VERSION,
  diagnostics: Object.freeze({
    level: "info",
  }),
  colors: Object.freeze({
    source: Object.freeze({
      kind: "builtin" as const,
      id: "coastline" as const,
    }),
  }),
  theme: Object.freeze({
    enabled: true,
    variant: "dark" as const,
    shell: Object.freeze({
      colors: true,
      fluidGlass: true,
    }),
    applications: Object.freeze({
      ghostty: Object.freeze({ mode: "default" as const }),
    }),
  }),
  fluidGlass: Object.freeze({
    enabled: false,
    material: Object.freeze({
      glassLevel: 0.5,
      blurLevel: null,
      tintLevel: null,
      lightMode: false,
      tintColor: null,
      refraction: 45,
      rimBand: 30,
      bevel: 30,
      rimWidth: 3,
      highlight: 0.18,
      shadow: 0.07,
      lightAngle: 90,
      specular: 0.21,
      chroma: 0.15,
      edgeDepth: 0.1,
      lens: 0.12,
      lensBand: 40,
      gloss: 0.14,
    }),
  }),
  dashPanels: DEFAULT_DASH_PANEL_COLLECTION,
  // 400ms tracks the compositor's stock layer speed on a tuned desktop, so
  // panel motion matches the rest of the session until the slider moves.
  animations: Object.freeze({
    enabled: true,
    durationMs: 400,
  }),
})
