import type { FluidGlassMaterialConfig } from "../../config/types.ts"
import { resolveVeilTint } from "./materialTint.ts"
import type { FluidGlassMaterial } from "./types.ts"

/**
 * Translates the user-facing material config into the v2 wire material.
 *
 * Two details are deliberate and easy to get wrong:
 *
 * `tint_enabled` is always true. In the renderer, `tint_enabled: false` does
 * not mean "no veil" — it substitutes a default-constructed colour, which is
 * white, and still applies it at full veil strength. The veil is unavoidable
 * by design (it is what makes the material read as frosted glass rather than
 * plain blur), so the colour is the only real control. We always send an
 * explicit, resolved colour.
 *
 * `blur_level` and `tint_level` are omitted rather than sent as null when
 * they should follow the glass level. The renderer's strict parser rejects a
 * null where it expects an optional number, and an absent field is already
 * defined to mean "derive from glass_level".
 */
export function buildWireMaterial(
  config: FluidGlassMaterialConfig,
): FluidGlassMaterial {
  const material: FluidGlassMaterial = {
    glass_level: config.glassLevel,
    light_mode: config.lightMode,
    tint_enabled: true,
    tint_color: resolveVeilTint({
      glassLevel: config.glassLevel,
      lightMode: config.lightMode,
      tintColor: config.tintColor,
    }),
    refraction: config.refraction,
    rim_band: config.rimBand,
    bevel: config.bevel,
    rim_width: config.rimWidth,
    highlight: config.highlight,
    shadow: config.shadow,
    light_angle: config.lightAngle,
    specular: config.specular,
    chroma: config.chroma,
    edge_depth: config.edgeDepth,
    lens: config.lens,
    lens_band: config.lensBand,
    gloss: config.gloss,
  }

  return Object.freeze({
    ...material,
    ...(config.blurLevel === null ? {} : { blur_level: config.blurLevel }),
    ...(config.tintLevel === null ? {} : { tint_level: config.tintLevel }),
  })
}

/** Structural equality, used to skip republishing an unchanged material. */
export function materialsEqual(
  left: FluidGlassMaterial,
  right: FluidGlassMaterial,
): boolean {
  return JSON.stringify(left) === JSON.stringify(right)
}
