import assert from "node:assert/strict"
import test from "node:test"

import { DEFAULT_CONFIG } from "../src/config/defaults.ts"
import {
  buildWireMaterial,
  materialsEqual,
} from "../src/services/fluidglass/material.ts"
import {
  luminance,
  neutralVeilTint,
  parseHexColor,
  resolveVeilTint,
  stainedVeilTint,
} from "../src/services/fluidglass/materialTint.ts"

/** One 8-bit step, the tightest tolerance a hex round-trip can hold. */
const ONE_STEP = 1 / 255

function lumaOf(hex) {
  const parsed = parseHexColor(hex)
  assert.ok(parsed, `expected a parseable color, got ${hex}`)
  return luminance(parsed)
}

test("the neutral veil walks the calibrated three stops", () => {
  assert.equal(neutralVeilTint(0, false), "#1F1F1F")
  assert.equal(neutralVeilTint(0.5, false), "#383838")
  assert.equal(neutralVeilTint(1, false), "#2E2E2E")

  assert.equal(neutralVeilTint(0, true), "#F2F2F2")
  assert.equal(neutralVeilTint(0.5, true), "#FAFAFA")
  assert.equal(neutralVeilTint(1, true), "#FFFFFF")
})

test("the neutral veil interpolates between stops, not past them", () => {
  const quarter = lumaOf(neutralVeilTint(0.25, false))
  assert.ok(quarter > lumaOf("#1F1F1F"))
  assert.ok(quarter < lumaOf("#383838"))

  // The dark ramp peaks at the middle stop and comes back down, so the top of
  // the range is darker than the middle rather than brighter.
  assert.ok(lumaOf(neutralVeilTint(1, false)) < lumaOf(neutralVeilTint(0.5, false)))
})

test("the neutral veil is achromatic so it contributes no hue", () => {
  for (const level of [0, 0.3, 0.5, 0.75, 1]) {
    for (const lightMode of [false, true]) {
      const color = parseHexColor(neutralVeilTint(level, lightMode))
      assert.equal(color.red, color.green)
      assert.equal(color.green, color.blue)
    }
  }
})

test("a stained veil keeps the neutral's luminance and only adds hue", () => {
  for (const accent of ["#7AA2F7", "#DCEBFF", "#FF0000", "#101010"]) {
    for (const level of [0, 0.5, 1]) {
      const neutral = lumaOf(neutralVeilTint(level, false))
      const stained = lumaOf(stainedVeilTint(accent, level, false))
      assert.ok(
        Math.abs(stained - neutral) <= ONE_STEP,
        `${accent} at ${level} shifted luminance ${neutral} -> ${stained}`,
      )
    }
  }
})

test("a stained veil still carries the accent's hue direction", () => {
  const stained = parseHexColor(stainedVeilTint("#7AA2F7", 0.5, false))
  assert.ok(stained.blue > stained.green)
  assert.ok(stained.green > stained.red)
})

test("an unparseable tint falls back to the neutral rather than a wrong color", () => {
  assert.equal(stainedVeilTint("not-a-color", 0.5, false), neutralVeilTint(0.5, false))
  assert.equal(resolveVeilTint({ glassLevel: 0.5, lightMode: false, tintColor: null }), "#383838")
})

test("the previous hardcoded tint was far brighter than the calibration", () => {
  // Regression guard for the defect this replaced: the veil is a luminance
  // compression, so shipping a near-white tint made the surface read as a
  // bright panel no matter what the rest of the material said.
  const previous = lumaOf("#DCEBFF")
  const calibrated = lumaOf(neutralVeilTint(0.5, false))
  assert.ok(previous > 0.9, "the previous tint was near-white")
  assert.ok(calibrated < 0.25, "the calibrated dark veil is dark")

  // Normalizing that same color is what makes it safe to use.
  const normalized = lumaOf(stainedVeilTint("#DCEBFF", 0.5, false))
  assert.ok(Math.abs(normalized - calibrated) <= ONE_STEP)
})

test("derived levels are omitted from the wire, not sent as null", () => {
  const material = buildWireMaterial(DEFAULT_CONFIG.fluidGlass.material)
  // The renderer's strict parser rejects a null where it expects an optional
  // number, and treats an absent field as "derive from glass_level".
  assert.equal("blur_level" in material, false)
  assert.equal("tint_level" in material, false)

  const explicit = buildWireMaterial({
    ...DEFAULT_CONFIG.fluidGlass.material,
    blurLevel: 0.85,
    tintLevel: 0.2,
  })
  assert.equal(explicit.blur_level, 0.85)
  assert.equal(explicit.tint_level, 0.2)
})

test("the wire material always carries an explicit resolved veil", () => {
  // tint_enabled: false does not disable the veil in the renderer - it
  // substitutes a default-constructed white and still applies it, so the only
  // safe form is an explicit color.
  const material = buildWireMaterial(DEFAULT_CONFIG.fluidGlass.material)
  assert.equal(material.tint_enabled, true)
  assert.equal(material.tint_color, "#383838")
})

test("the wire material carries the whole parameter set in renderer casing", () => {
  const material = buildWireMaterial(DEFAULT_CONFIG.fluidGlass.material)
  assert.deepEqual(Object.keys(material).sort(), [
    "bevel",
    "chroma",
    "edge_depth",
    "glass_level",
    "gloss",
    "highlight",
    "lens",
    "lens_band",
    "light_angle",
    "light_mode",
    "refraction",
    "rim_band",
    "rim_width",
    "shadow",
    "specular",
    "tint_color",
    "tint_enabled",
  ])
  assert.equal(material.edge_depth, 0.1)
  assert.equal(material.highlight, 0.18)
  assert.equal(material.shadow, 0.07)
})

test("material equality tracks the resolved wire form", () => {
  const base = DEFAULT_CONFIG.fluidGlass.material
  assert.equal(
    materialsEqual(buildWireMaterial(base), buildWireMaterial({ ...base })),
    true,
  )
  assert.equal(
    materialsEqual(
      buildWireMaterial(base),
      buildWireMaterial({ ...base, glassLevel: 0.75 }),
    ),
    false,
  )
  // A tint change that resolves to the same veil is not a republish.
  assert.equal(
    materialsEqual(
      buildWireMaterial(base),
      buildWireMaterial({ ...base, tintColor: "#383838" }),
    ),
    true,
  )
})
