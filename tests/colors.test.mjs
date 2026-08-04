import assert from "node:assert/strict"
import test from "node:test"

import {
  builtinPalette,
  builtinPalettes,
} from "../src/colors/catalog.ts"
import {
  contrastRatio,
  normalizeHex,
} from "../src/colors/colorMath.ts"
import { ColorsRuntime } from "../src/colors/ColorsRuntime.ts"
import {
  FileColorsStateStore,
  resolveColorsStatePath,
} from "../src/colors/ColorsStateStore.ts"
import {
  COLORS_PROTOCOL_VERSION,
  parseColorsSupervisorMessage,
  parseColorsWorkerMessage,
} from "../src/colors/protocol.ts"
import {
  companionHueDistance,
  validateBundle,
} from "../src/colors/validation.ts"

test("the built-in catalog is stable, immutable, attributed, and complete", () => {
  const palettes = builtinPalettes()
  assert.deepEqual(
    palettes.map(({ paletteId, displayName, provenance }) => ({
      paletteId,
      displayName,
      license: provenance.license,
    })),
    [
      { paletteId: "builtin:coastline", displayName: "Coastline", license: "GPL-3.0-or-later" },
      { paletteId: "builtin:nord", displayName: "Nord", license: "MIT" },
      { paletteId: "builtin:dracula", displayName: "Dracula", license: "MIT" },
    ],
  )
  for (const palette of palettes) {
    assert.equal(Object.isFrozen(palette), true)
    assert.equal(Object.isFrozen(palette.schemes.dark), true)
    assert.equal(validateBundle(palette).dark.valid, true, palette.paletteId)
    assert.equal(validateBundle(palette).light.valid, true, palette.paletteId)
    assert.match(palette.generationFingerprint, /^fnv1a64:[0-9a-f]{16}$/)
  }
})

test("the Coastline neutral ladder and generated accents are fixed", () => {
  const palette = builtinPalette("coastline")
  assert.deepEqual(
    {
      dark: {
        canvas: palette.schemes.dark.canvas,
        surface: palette.schemes.dark.surface,
        overlay: palette.schemes.dark.surfaceOverlay,
        muted: palette.schemes.dark.surfaceMuted,
        accent: palette.schemes.dark.accent,
        companion: palette.schemes.dark.companion,
      },
      light: {
        canvas: palette.schemes.light.canvas,
        surface: palette.schemes.light.surface,
        overlay: palette.schemes.light.surfaceOverlay,
        muted: palette.schemes.light.surfaceMuted,
        accent: palette.schemes.light.accent,
        companion: palette.schemes.light.companion,
      },
    },
    {
      dark: {
        canvas: "#141414",
        surface: "#242424",
        overlay: "#343434",
        muted: "#444444",
        accent: "#81AAFF",
        companion: "#00BAE8",
      },
      light: {
        canvas: "#D0D0D0",
        surface: "#E0E0E0",
        overlay: "#F0F0F0",
        muted: "#C0C0C0",
        accent: "#0059C5",
        companion: "#006783",
      },
    },
  )
  assert.ok(Math.abs(companionHueDistance(palette.schemes.dark) - 40) < 2)
  assert.ok(Math.abs(companionHueDistance(palette.schemes.light) - 40) < 2)
})

test("Nord and Dracula preserve authoritative identifying swatches", () => {
  const nord = builtinPalette("nord")
  assert.equal(nord.schemes.dark.canvas, "#2E3440")
  assert.equal(nord.schemes.dark.accent, "#88C0D0")
  assert.equal(nord.schemes.light.canvas, "#ECEFF4")

  const dracula = builtinPalette("dracula")
  assert.equal(dracula.schemes.dark.canvas, "#282A36")
  assert.equal(dracula.schemes.dark.accent, "#BD93F9")
  assert.equal(dracula.schemes.light.canvas, "#FFFBEB")
  assert.equal(dracula.schemes.light.accent, "#644AC9")
})

test("linear-sRGB contrast matches reference vectors", () => {
  assert.equal(normalizeHex("#aabbcc"), "#AABBCC")
  assert.equal(contrastRatio("#000000", "#FFFFFF"), 21)
  assert.ok(Math.abs(contrastRatio("#777777", "#FFFFFF") - 4.478) < 0.01)
  assert.throws(() => normalizeHex("#abcd"), /Invalid opaque sRGB/)
})

test("the Colors runtime publishes atomically and avoids generation churn", () => {
  const runtime = new ColorsRuntime()
  assert.equal(runtime.status.state, "unavailable")
  assert.equal(Object.isFrozen(runtime.status), true)
  const first = runtime.configure({ source: { kind: "builtin", id: "coastline" } })
  assert.equal(first.published, true)
  assert.equal(first.status.snapshot.serviceGeneration, 1)
  const unchanged = runtime.configure({ source: { kind: "builtin", id: "coastline" } })
  assert.equal(unchanged.published, false)
  assert.equal(unchanged.status.snapshot.serviceGeneration, 1)
  const changed = runtime.configure({ source: { kind: "builtin", id: "nord" } })
  assert.equal(changed.published, true)
  assert.equal(changed.status.snapshot.serviceGeneration, 2)
  assert.equal(changed.status.snapshot.bundle.paletteId, "builtin:nord")
})

test("the Colors protocol is strict, correlated, and canonicalizes snapshots", () => {
  const configure = {
    type: "configure",
    protocolVersion: COLORS_PROTOCOL_VERSION,
    id: 4,
    configurationGeneration: 7,
    configuration: { source: { kind: "builtin", id: "nord" } },
  }
  assert.deepEqual(parseColorsSupervisorMessage(JSON.stringify(configure)), configure)
  assert.equal(
    parseColorsSupervisorMessage(JSON.stringify({
      ...configure,
      configuration: { source: { kind: "wallpaper" } },
    })),
    null,
  )
  assert.deepEqual(
    parseColorsSupervisorMessage(JSON.stringify({ ...configure, extra: true })),
    configure,
    "unknown envelope fields do not alter the versioned payload",
  )

  const runtime = new ColorsRuntime()
  const status = runtime.configure({ source: { kind: "builtin", id: "nord" } }).status
  const event = parseColorsWorkerMessage(JSON.stringify({
    type: "palette-published",
    protocolVersion: COLORS_PROTOCOL_VERSION,
    status,
  }))
  assert.equal(event.type, "palette-published")
  assert.equal(event.status.snapshot.bundle, builtinPalette("nord"))
  assert.equal(
    parseColorsWorkerMessage(JSON.stringify({
      type: "palette-published",
      protocolVersion: COLORS_PROTOCOL_VERSION,
      status: {
        ...status,
        snapshot: {
          ...status.snapshot,
          bundle: { ...status.snapshot.bundle, generationFingerprint: "changed" },
        },
      },
    })),
    null,
  )
})

test("last-known-good state is small, validated, and restored canonically", async () => {
  const files = new Map()
  const fileSystem = {
    async readText(path) {
      return files.has(path)
        ? { status: "found", content: files.get(path) }
        : { status: "missing" }
    },
    async writeTextAtomically(path, content) {
      files.set(path, content)
      return { status: "written" }
    },
  }
  const store = new FileColorsStateStore("/state/colors.json", fileSystem)
  const status = new ColorsRuntime().configure({
    source: { kind: "builtin", id: "dracula" },
  }).status
  await store.save(status)
  const persisted = JSON.parse(files.get("/state/colors.json"))
  assert.deepEqual(Object.keys(persisted).sort(), [
    "formatVersion",
    "generationFingerprint",
    "paletteId",
    "serviceGeneration",
  ])
  const restored = await store.load()
  assert.equal(restored.state, "retained")
  assert.equal(restored.snapshot.bundle, builtinPalette("dracula"))

  files.set("/state/colors.json", JSON.stringify({ ...persisted, generationFingerprint: "stale" }))
  assert.equal(await store.load(), null)
})

test("Colors state follows XDG state conventions", () => {
  assert.equal(
    resolveColorsStatePath({ XDG_STATE_HOME: "/tmp/state/", HOME: "/ignored" }),
    "/tmp/state/hyprshelld/colors.json",
  )
  assert.equal(
    resolveColorsStatePath({ HOME: "/home/test" }),
    "/home/test/.local/state/hyprshelld/colors.json",
  )
  assert.throws(() => resolveColorsStatePath({}), /HOME is unavailable/)
})
