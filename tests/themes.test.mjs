import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

import { builtinPalette } from "../src/colors/catalog.ts"
import { ThemeRuntime } from "../src/themes/ThemeRuntime.ts"
import {
  THEME_COMPONENT_ID,
  THEME_PROTOCOL_VERSION,
  parseThemeSupervisorMessage,
  parseThemeWorkerMessage,
} from "../src/themes/protocol.ts"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))

function configuration(overrides = {}) {
  const theme = overrides.theme ?? {
    enabled: true,
    variant: "dark",
    shell: { colors: true, fluidGlass: true },
    applications: { ghostty: { mode: "default" } },
  }
  return {
    theme,
    palette: Object.hasOwn(overrides, "palette")
      ? overrides.palette
      : builtinPalette("coastline"),
    globalFluidGlassEnabled: overrides.globalFluidGlassEnabled ?? true,
  }
}

test("a complete palette produces one immutable shell presentation", async () => {
  const runtime = new ThemeRuntime()
  const first = await runtime.configure(configuration())
  assert.equal(first.published, true)
  assert.equal(first.status.state, "palette")
  assert.equal(first.status.presentation.paletteId, "builtin:coastline")
  assert.equal(first.status.presentation.variant, "dark")
  assert.equal(first.status.presentation.fluidGlassEnabled, true)
  assert.match(first.status.presentation.stylesheet, /hyprshelld-bar-surface/)
  assert.match(first.status.presentation.stylesheet, /#ECECEC/i)
  assert.equal(Object.isFrozen(first.status), true)
  assert.equal(Object.isFrozen(first.status.presentation), true)

  const unchanged = await runtime.configure(configuration())
  assert.equal(unchanged.published, false)
  assert.equal(
    unchanged.status.presentation.generation,
    first.status.presentation.generation,
  )
})

test("dark and light variants produce distinct palette presentations", async () => {
  const runtime = new ThemeRuntime()
  const dark = (await runtime.configure(configuration())).status.presentation
  const light = (await runtime.configure(configuration({
    theme: {
      enabled: true,
      variant: "light",
      shell: { colors: true, fluidGlass: true },
      applications: { ghostty: { mode: "default" } },
    },
  }))).status.presentation
  assert.notEqual(dark.generationFingerprint, light.generationFingerprint)
  assert.notEqual(dark.stylesheet, light.stylesheet)
  assert.match(light.stylesheet, /#1A1A1A/i)
})

test("the master switch restores native GTK and disables shell glass", async () => {
  const presentation = (await new ThemeRuntime().configure(configuration({
    theme: {
      enabled: false,
      variant: "dark",
      shell: { colors: true, fluidGlass: true },
      applications: { ghostty: { mode: "default" } },
    },
  }))).status.presentation
  assert.equal(presentation.state, "native")
  assert.equal(presentation.stylesheet, "")
  assert.equal(presentation.fluidGlassEnabled, false)
  assert.equal(presentation.fallbackReason, "theme-disabled")
})

test("shell color and Fluid Glass policy remain independent", async () => {
  const nativeGlass = (await new ThemeRuntime().configure(configuration({
    theme: {
      enabled: true,
      variant: "dark",
      shell: { colors: false, fluidGlass: true },
      applications: { ghostty: { mode: "default" } },
    },
  }))).status.presentation
  assert.equal(nativeGlass.state, "native")
  assert.equal(nativeGlass.stylesheet, "")
  assert.equal(nativeGlass.fluidGlassEnabled, true)
  assert.equal(nativeGlass.fallbackReason, "shell-colors-disabled")

  const coloredNeutral = (await new ThemeRuntime().configure(configuration({
    theme: {
      enabled: true,
      variant: "dark",
      shell: { colors: true, fluidGlass: false },
      applications: { ghostty: { mode: "default" } },
    },
  }))).status.presentation
  assert.equal(coloredNeutral.state, "palette")
  assert.notEqual(coloredNeutral.stylesheet, "")
  assert.equal(coloredNeutral.fluidGlassEnabled, false)
})

test("global Fluid Glass disable cannot be bypassed by Theme policy", async () => {
  const presentation = (await new ThemeRuntime().configure(configuration({
    globalFluidGlassEnabled: false,
  }))).status.presentation
  assert.equal(presentation.state, "palette")
  assert.equal(presentation.fluidGlassEnabled, false)
})

test("a missing requested palette degrades to readable native styling", async () => {
  const presentation = (await new ThemeRuntime().configure(configuration({
    palette: null,
  }))).status.presentation
  assert.equal(presentation.state, "degraded")
  assert.equal(presentation.stylesheet, "")
  assert.equal(presentation.paletteId, null)
  assert.equal(presentation.fallbackReason, "palette-unavailable")
})

test("the Theme protocol is strict, correlated, and canonicalizes palettes", () => {
  const message = {
    type: "configure",
    protocolVersion: THEME_PROTOCOL_VERSION,
    id: 7,
    configurationGeneration: 3,
    configuration: configuration(),
  }
  assert.deepEqual(parseThemeSupervisorMessage(JSON.stringify(message)), message)
  assert.equal(
    parseThemeSupervisorMessage(JSON.stringify({ ...message, extra: true })),
    null,
  )
  assert.equal(
    parseThemeSupervisorMessage(JSON.stringify({
      ...message,
      configuration: {
        ...message.configuration,
        theme: { ...message.configuration.theme, unexpected: true },
      },
    })),
    null,
  )
  assert.deepEqual(
    parseThemeWorkerMessage(JSON.stringify({
      type: "hello",
      protocolVersion: THEME_PROTOCOL_VERSION,
      componentId: THEME_COMPONENT_ID,
    })),
    {
      type: "hello",
      protocolVersion: THEME_PROTOCOL_VERSION,
      componentId: THEME_COMPONENT_ID,
    },
  )
})

test("native base styling follows GTK tokens and generated CSS owns no geometry", async () => {
  const base = readFileSync(join(projectRoot, "src/styles/bar.css"), "utf8")
  const generated = (await new ThemeRuntime().configure(configuration()))
    .status.presentation.stylesheet
  assert.match(base, /@window_bg_color/)
  assert.match(base, /@window_fg_color/)
  assert.doesNotMatch(base, /rgba\(20, 24, 34/)
  assert.doesNotMatch(generated, /\b(margin|padding|min-width|min-height|width|height)\s*:/)
  assert.match(generated, /background-color: transparent/)
})
