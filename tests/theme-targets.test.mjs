import assert from "node:assert/strict"
import test from "node:test"

import { builtinPalette } from "../src/colors/catalog.ts"
import { ThemeRuntime } from "../src/themes/ThemeRuntime.ts"
import {
  THEME_PROTOCOL_VERSION,
  parseThemeWorkerMessage,
} from "../src/themes/protocol.ts"
import {
  addGhosttyManagedBlock,
  GhosttyThemeAdapter,
  ghosttyTheme,
  reloadGhostty,
  removeGhosttyManagedBlock,
  validateGhosttyTheme,
} from "../src/themes/adapters/GhosttyThemeAdapter.ts"
import { ThemeTargetManager } from "../src/themes/adapters/ThemeTargetManager.ts"

const paths = Object.freeze({
  preferredConfig: "/config/ghostty/config.ghostty",
  legacyConfig: "/config/ghostty/config",
  managedConfig: "/config/ghostty/hyprshelld/theme.conf",
  managedTheme: "/config/ghostty/themes/hyprshelld",
})

class MemoryFiles {
  constructor(initial = {}, failWrites = []) {
    this.files = new Map(Object.entries(initial))
    this.failWrites = new Set(failWrites)
    this.writes = []
    this.deletes = []
  }

  async readText(path) {
    return this.files.has(path)
      ? { status: "found", content: this.files.get(path) }
      : { status: "missing" }
  }

  async writeTextAtomically(path, content) {
    this.writes.push({ path, content })
    if (this.failWrites.has(path)) {
      return { status: "error", message: "deliberate write failure" }
    }
    this.files.set(path, content)
    return { status: "written" }
  }

  async deleteFile(path) {
    this.deletes.push(path)
    return this.files.delete(path)
      ? { status: "deleted" }
      : { status: "missing" }
  }
}

function request(overrides = {}) {
  const palette = Object.hasOwn(overrides, "palette")
    ? overrides.palette
    : builtinPalette("coastline")
  const variant = overrides.variant ?? "dark"
  return {
    themeEnabled: overrides.themeEnabled ?? true,
    requestedMode: overrides.requestedMode ?? "colors",
    variant,
    paletteId: palette?.paletteId ?? null,
    generationFingerprint: palette?.generationFingerprint ?? null,
    colors: palette?.schemes[variant] ?? null,
    terminal: palette?.terminal[variant] ?? null,
  }
}

function adapter(files, options = {}) {
  let reloads = 0
  return {
    adapter: new GhosttyThemeAdapter({
      fileSystem: files,
      paths,
      detected: () => options.detected ?? true,
      reload: async () => {
        reloads += 1
        return options.reload ?? "reloaded"
      },
    }),
    reloads: () => reloads,
  }
}

test("Ghostty receives semantic colors and one complete ANSI palette", () => {
  const content = ghosttyTheme(request())
  assert.equal(validateGhosttyTheme(content), true)
  assert.match(content, /^background = #141414$/m)
  assert.match(content, /^foreground = #ECECEC$/m)
  assert.match(content, /^cursor-color = #[0-9A-F]{6}$/m)
  assert.equal(content.match(/^palette = /gm)?.length, 16)
  assert.doesNotMatch(content, /font|window|opacity|padding/)
})

test("managed activation is exact, idempotent, and preserves user content", () => {
  const original = "theme = user-theme\nfont-family = User Font\n"
  const activated = addGhosttyManagedBlock(original)
  assert.ok(activated)
  assert.match(activated, /^theme = user-theme$/m)
  assert.equal(addGhosttyManagedBlock(activated), activated)
  assert.equal(removeGhosttyManagedBlock(activated), original)
  assert.equal(
    addGhosttyManagedBlock("# HyprShelld managed theme: begin\nbroken\n"),
    null,
  )
})

test("Ghostty colors activate once and an unchanged generation causes no churn", async () => {
  const original = "theme = user-theme\nfont-family = User Font\n"
  const files = new MemoryFiles({ [paths.preferredConfig]: original })
  const target = adapter(files)

  const first = await target.adapter.apply(request())
  assert.equal(first.state, "applied")
  assert.equal(first.effectiveMode, "colors")
  assert.equal(first.reload, "reloaded")
  assert.equal(target.reloads(), 1)
  assert.match(files.files.get(paths.preferredConfig), /^theme = user-theme$/m)
  assert.match(
    files.files.get(paths.preferredConfig),
    /^config-file = \?hyprshelld\/theme\.conf$/m,
  )
  assert.equal(files.files.get(paths.managedConfig), "theme = hyprshelld\n")
  assert.equal(validateGhosttyTheme(files.files.get(paths.managedTheme)), true)

  const writes = files.writes.length
  const second = await target.adapter.apply(request())
  assert.equal(second.state, "applied")
  assert.equal(second.reload, "not-requested")
  assert.equal(target.reloads(), 1)
  assert.equal(files.writes.length, writes)
})

test("App Default removes only owned Ghostty configuration", async () => {
  const original = "theme = user-theme\nfont-family = User Font\n"
  const files = new MemoryFiles({ [paths.preferredConfig]: original })
  const target = adapter(files)
  await target.adapter.apply(request())

  const restored = await target.adapter.apply(request({
    requestedMode: "default",
  }))
  assert.equal(restored.state, "default")
  assert.equal(restored.effectiveMode, "default")
  assert.equal(restored.reload, "reloaded")
  assert.equal(files.files.get(paths.preferredConfig), original)
  assert.equal(files.files.has(paths.managedConfig), false)
  assert.equal(files.files.has(paths.managedTheme), false)
})

test("the last-loaded legacy config is the sole activation point", async () => {
  const files = new MemoryFiles({
    [paths.preferredConfig]: "theme = preferred\n",
    [paths.legacyConfig]: "theme = legacy\n",
  })
  const target = adapter(files)
  await target.adapter.apply(request())
  assert.doesNotMatch(
    files.files.get(paths.preferredConfig),
    /HyprShelld managed theme/,
  )
  assert.match(files.files.get(paths.legacyConfig), /HyprShelld managed theme/)
})

test("cleaning a stale activation reloads the effective Ghostty configuration", async () => {
  const active = addGhosttyManagedBlock("theme = legacy\n")
  const stale = addGhosttyManagedBlock("theme = preferred\n")
  assert.ok(active)
  assert.ok(stale)
  const files = new MemoryFiles({
    [paths.preferredConfig]: stale,
    [paths.legacyConfig]: active,
    [paths.managedConfig]: "theme = hyprshelld\n",
    [paths.managedTheme]: ghosttyTheme(request()),
  })
  const target = adapter(files)

  const result = await target.adapter.apply(request())
  assert.equal(result.state, "applied")
  assert.equal(result.reload, "reloaded")
  assert.equal(target.reloads(), 1)
  assert.equal(files.files.get(paths.preferredConfig), "theme = preferred\n")
  assert.equal(files.files.get(paths.legacyConfig), active)
})

test("unavailable targets and palettes never claim or redirect ownership", async () => {
  const unavailableFiles = new MemoryFiles({
    [paths.preferredConfig]: "theme = user-theme\n",
  })
  const unavailable = adapter(unavailableFiles, { detected: false })
  const missingTarget = await unavailable.adapter.apply(request())
  assert.equal(missingTarget.state, "unavailable")
  assert.equal(missingTarget.fallbackReason, "target-unavailable")
  assert.equal(unavailableFiles.writes.length, 0)

  const retainedFiles = new MemoryFiles({
    [paths.preferredConfig]: addGhosttyManagedBlock("theme = user-theme\n"),
    [paths.managedConfig]: "theme = hyprshelld\n",
    [paths.managedTheme]: ghosttyTheme(request()),
  })
  const retained = adapter(retainedFiles)
  const missingPalette = await retained.adapter.apply(request({ palette: null }))
  assert.equal(missingPalette.state, "retained")
  assert.equal(missingPalette.effectiveMode, "colors")
  assert.equal(missingPalette.fallbackReason, "palette-unavailable")
  assert.equal(retainedFiles.writes.length, 0)

  const incompleteFiles = new MemoryFiles({
    [paths.preferredConfig]: addGhosttyManagedBlock("theme = user-theme\n"),
  })
  const incomplete = adapter(incompleteFiles)
  const incompletePalette = await incomplete.adapter.apply(request({
    palette: null,
  }))
  assert.equal(incompletePalette.state, "unavailable")
  assert.equal(incompletePalette.effectiveMode, "default")
  assert.equal(incompletePalette.fallbackReason, "palette-unavailable")
  assert.equal(incompleteFiles.writes.length, 0)
})

test("an activation failure rolls back newly generated artifacts", async () => {
  const original = "theme = user-theme\n"
  const files = new MemoryFiles(
    { [paths.preferredConfig]: original },
    [paths.preferredConfig],
  )
  const target = adapter(files)
  const result = await target.adapter.apply(request())
  assert.equal(result.state, "failed")
  assert.equal(result.fallbackReason, "write-failed")
  assert.equal(files.files.get(paths.preferredConfig), original)
  assert.equal(files.files.has(paths.managedConfig), false)
  assert.equal(files.files.has(paths.managedTheme), false)
})

test("malformed ownership markers fail closed without touching configuration", async () => {
  const original = "# HyprShelld managed theme: begin\nbroken\n"
  const files = new MemoryFiles({ [paths.preferredConfig]: original })
  const target = adapter(files)
  const result = await target.adapter.apply(request())
  assert.equal(result.state, "failed")
  assert.equal(result.fallbackReason, "configuration-conflict")
  assert.equal(files.files.get(paths.preferredConfig), original)
  assert.equal(files.writes.length, 0)
})

test("application ownership does not churn the shell presentation generation", async () => {
  const files = new MemoryFiles()
  const ghostty = adapter(files)
  const runtime = new ThemeRuntime(new ThemeTargetManager([ghostty.adapter]))
  const palette = builtinPalette("coastline")
  const base = {
    enabled: true,
    variant: "dark",
    shell: { colors: true, fluidGlass: true },
  }
  const first = await runtime.configure({
    theme: { ...base, applications: { ghostty: { mode: "default" } } },
    palette,
    globalFluidGlassEnabled: true,
  })
  const second = await runtime.configure({
    theme: { ...base, applications: { ghostty: { mode: "colors" } } },
    palette,
    globalFluidGlassEnabled: true,
  })
  assert.equal(second.published, false)
  assert.equal(
    second.status.presentation.generation,
    first.status.presentation.generation,
  )
  assert.equal(second.status.targets[0].state, "applied")

  const event = {
    type: "theme-published",
    protocolVersion: THEME_PROTOCOL_VERSION,
    status: second.status,
  }
  assert.deepEqual(parseThemeWorkerMessage(JSON.stringify(event)), event)
  assert.equal(
    parseThemeWorkerMessage(JSON.stringify({
      ...event,
      status: {
        ...event.status,
        targets: [{ ...event.status.targets[0], privatePath: "/private" }],
      },
    })),
    null,
  )
})

test("Ghostty reload distinguishes stopped units from execution failures", async () => {
  const stopped = await reloadGhostty({
    run: async () => ({
      ok: false,
      kind: "nonzero-exit",
      message: "inactive",
      stdout: "inactive\n",
      stderr: "",
      exitCode: 3,
    }),
  })
  assert.equal(stopped, "not-running")

  const failed = await reloadGhostty({
    run: async () => ({
      ok: false,
      kind: "timeout",
      message: "timed out",
      stdout: "",
      stderr: "",
      exitCode: null,
    }),
  })
  assert.equal(failed, "failed")
})
