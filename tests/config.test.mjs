import assert from "node:assert/strict"
import test from "node:test"

import { ConfigService } from "../src/config/ConfigService.ts"
import { DEFAULT_CONFIG } from "../src/config/defaults.ts"
import {
  resolveConfigPath,
  resolveLegacyConfigPath,
  selectConfigPath,
} from "../src/config/paths.ts"
import { validateConfigDocument } from "../src/config/validation.ts"
import { DiagnosticService } from "../src/diagnostics/DiagnosticService.ts"

function serviceFor(readResult) {
  const records = []
  const diagnostics = new DiagnosticService("debug", (record) => {
    records.push(record)
  })
  const fileSystem = {
    paths: [],
    async readText(path) {
      this.paths.push(path)
      return readResult
    },
  }
  return {
    config: new ConfigService("/config/hyprshelld.json", fileSystem, diagnostics),
    fileSystem,
    records,
  }
}

test("resolves the XDG configuration path", () => {
  assert.equal(
    resolveConfigPath({
      XDG_CONFIG_HOME: "/tmp/config/",
      HOME: "/home/ignored",
    }),
    "/tmp/config/hyprshelld/config.json",
  )
})

test("falls back to HOME when XDG_CONFIG_HOME is absent", () => {
  assert.equal(
    resolveConfigPath({ HOME: "/home/example" }),
    "/home/example/.config/hyprshelld/config.json",
  )
  assert.throws(() => resolveConfigPath({}), /HOME is unavailable/)
})

test("selects the former product configuration only as a compatibility fallback", () => {
  const environment = { XDG_CONFIG_HOME: "/tmp/config" }
  const current = "/tmp/config/hyprshelld/config.json"
  const legacy = "/tmp/config/hyprglassshell/config.json"

  assert.equal(resolveLegacyConfigPath(environment), legacy)
  assert.equal(selectConfigPath(environment, () => false), current)
  assert.equal(selectConfigPath(environment, (path) => path === legacy), legacy)
  assert.equal(
    selectConfigPath(environment, (path) => path === current || path === legacy),
    current,
  )
})

test("uses defaults without writing when the file is missing", async () => {
  const { config, fileSystem, records } = serviceFor({ status: "missing" })
  const result = await config.load()
  assert.equal(result.validity, "defaults")
  assert.deepEqual(result.effective, DEFAULT_CONFIG)
  assert.deepEqual(fileSystem.paths, ["/config/hyprshelld.json"])
  assert.equal(records[0].code, "config-missing")
})

test("loads and freezes a valid configuration", async () => {
  const document = {
    version: 2,
    diagnostics: { level: "debug" },
    colors: { source: { kind: "builtin", id: "nord" } },
    fluidGlass: {
      enabled: true,
      material: {
        glassLevel: 0.25,
        blurLevel: 0.8,
        lightMode: true,
        tintColor: "#abcdef",
        highlight: 0.5,
      },
    },
    dashPanels: {
      nextOrdinal: 8,
      panels: [{
        id: "dash1",
        displayName: "Primary Panel",
        enabled: true,
        anchoring: false,
        edge: "right",
        fluidGlassEnabled: true,
        monitorTarget: {
          mode: "selected",
          connectors: ["HDMI-A-2", "DP-2"],
        },
      }],
    },
    animations: { enabled: false, durationMs: 250 },
  }
  const { config } = serviceFor({
    status: "found",
    content: JSON.stringify(document),
  })
  const result = await config.load()
  assert.equal(result.validity, "valid")
  assert.deepEqual(result.effective, {
    version: 2,
    diagnostics: { level: "debug" },
    colors: { source: { kind: "builtin", id: "nord" } },
    theme: {
      enabled: true,
      variant: "light",
      shell: { colors: true, fluidGlass: true },
      applications: { ghostty: { mode: "default" } },
    },
    animations: { enabled: false, durationMs: 250 },
    fluidGlass: {
      enabled: true,
      material: {
        glassLevel: 0.25,
        blurLevel: 0.8,
        tintLevel: null,
        lightMode: true,
        tintColor: "#ABCDEF",
        refraction: 45,
        rimBand: 30,
        bevel: 30,
        rimWidth: 3,
        highlight: 0.5,
        shadow: 0.07,
        lightAngle: 90,
        specular: 0.21,
        chroma: 0.15,
        edgeDepth: 0.1,
        lens: 0.12,
        lensBand: 40,
        gloss: 0.14,
      },
    },
    dashPanels: {
      nextOrdinal: 8,
      panels: [{
        id: "dash1",
        displayName: "Primary Panel",
        enabled: true,
        anchoring: false,
        edge: "right",
        fluidGlassEnabled: true,
        monitorTarget: {
          mode: "selected",
          connectors: ["DP-2", "HDMI-A-2"],
        },
        floatingGeometry: {
          margins: { top: 8, right: 12, bottom: 8, left: 12 },
          roundness: 18,
        },
      }],
    },
  })
  assert.equal(Object.isFrozen(result.effective), true)
  assert.equal(Object.isFrozen(result.effective.fluidGlass.material), true)
  assert.equal(Object.isFrozen(result.effective.dashPanels), true)
  assert.equal(Object.isFrozen(result.effective.dashPanels.panels), true)
  assert.equal(Object.isFrozen(result.effective.dashPanels.panels[0]), true)
  assert.equal(
    Object.isFrozen(
      result.effective.dashPanels.panels[0].monitorTarget.connectors,
    ),
    true,
  )
  assert.equal(
    Object.isFrozen(
      result.effective.dashPanels.panels[0].floatingGeometry.margins,
    ),
    true,
  )
})

for (const [name, content, code] of [
  ["empty file", " \n", "config-empty"],
  ["invalid JSON", "{", "invalid-json"],
]) {
  test(`falls back safely for ${name}`, async () => {
    const { config } = serviceFor({ status: "found", content })
    const result = await config.load()
    assert.equal(result.validity, "invalid")
    assert.deepEqual(result.effective, DEFAULT_CONFIG)
    assert.equal(result.diagnostics[0].code, code)
    assert.doesNotMatch(result.diagnostics[0].message, /active/i)
  })
}

test("falls back safely for a read failure", async () => {
  const { config } = serviceFor({
    status: "error",
    message: "permission denied",
  })
  const result = await config.load()
  assert.equal(result.validity, "invalid")
  assert.equal(result.diagnostics[0].code, "config-read-failed")
})

test("rejects a non-object root", () => {
  const result = validateConfigDocument([])
  assert.equal(result.validity, "invalid")
  assert.equal(result.diagnostics[0].code, "wrong-root-type")
})

test("rejects unsupported future and unrecognized older versions", () => {
  const future = validateConfigDocument({ version: 3 })
  assert.equal(future.validity, "unsupported")
  assert.equal(future.diagnostics[0].code, "unsupported-version")

  const older = validateConfigDocument({ version: 0 })
  assert.equal(older.validity, "invalid")
  assert.equal(older.diagnostics[0].code, "migration-required")
})

test("recovers invalid fields independently and reports unknown keys", () => {
  const result = validateConfigDocument({
    version: 2,
    unexpected: true,
    diagnostics: { level: "verbose", extra: 1 },
    fluidGlass: {
      enabled: "yes",
      material: {
        glassLevel: 4,
        refraction: 500,
        tintColor: "blue",
        future: true,
      },
    },
  })

  assert.equal(result.validity, "recovered")
  assert.deepEqual(result.effective, DEFAULT_CONFIG)
  assert.equal(
    result.diagnostics.filter(({ code }) => code === "unknown-field").length,
    3,
  )
  assert.equal(
    result.diagnostics.filter(({ code }) => code === "invalid-field").length,
    5,
  )
})

test("reads the previous version 1 tint shape without failing the document", () => {
  const result = validateConfigDocument({
    version: 1,
    fluidGlass: {
      enabled: true,
      material: {
        glassLevel: 0.5,
        tintEnabled: false,
        tintColor: "#7aa2f7",
      },
    },
  })

  assert.equal(result.validity, "migrated")
  assert.equal(result.effective.fluidGlass.enabled, true)
  assert.equal(result.effective.fluidGlass.material.tintColor, "#7AA2F7")
  assert.equal(
    result.diagnostics.some(
      ({ code, path }) =>
        code === "unknown-field" &&
        path === "fluidGlass.material.tintEnabled",
    ),
    true,
  )
})

test("does not depend on the real filesystem", async () => {
  const { config, fileSystem } = serviceFor({
    status: "found",
    content: '{"version":2}',
  })
  await config.load()
  assert.deepEqual(fileSystem.paths, ["/config/hyprshelld.json"])
})

test("migrates version 1 in memory without losing existing user intent", () => {
  const result = validateConfigDocument({
    version: 1,
    diagnostics: { level: "warning" },
    fluidGlass: {
      enabled: true,
      material: {
        glassLevel: 0.8,
        blurLevel: 0.25,
        tintColor: "#7aa2f7",
      },
    },
  })

  assert.equal(result.validity, "migrated")
  assert.equal(result.effective.version, 2)
  assert.deepEqual(result.effective.colors, DEFAULT_CONFIG.colors)
  assert.equal(result.effective.diagnostics.level, "warning")
  assert.equal(result.effective.fluidGlass.enabled, true)
  assert.equal(result.effective.fluidGlass.material.glassLevel, 0.8)
  assert.equal(result.effective.fluidGlass.material.blurLevel, 0.25)
  assert.equal(result.effective.fluidGlass.material.tintColor, "#7AA2F7")
  assert.deepEqual(result.effective.dashPanels, {
    nextOrdinal: 2,
    panels: [{
      id: "dash1",
      displayName: "Dash Panel",
      enabled: true,
      anchoring: true,
      edge: "top",
      fluidGlassEnabled: true,
      monitorTarget: { mode: "all" },
      floatingGeometry: {
        margins: { top: 8, right: 12, bottom: 8, left: 12 },
        roundness: 18,
      },
    }],
  })
  assert.equal(
    result.diagnostics.some(
      ({ code, path }) =>
        code === "configuration-migrated" && path === "version",
    ),
    true,
  )
  assert.equal(result.parsed.version, 1)
})

test("Colors defaults safely and accepts every shipped built-in", () => {
  assert.deepEqual(
    validateConfigDocument({ version: 2 }).effective.colors,
    { source: { kind: "builtin", id: "coastline" } },
  )
  for (const id of ["coastline", "nord", "dracula"]) {
    const result = validateConfigDocument({
      version: 2,
      colors: { source: { kind: "builtin", id } },
    })
    assert.equal(result.validity, "valid", id)
    assert.equal(result.effective.colors.source.id, id)
  }
})

test("the former built-in palette name resolves to Coastline in memory", () => {
  const result = validateConfigDocument({
    version: 2,
    colors: { source: { kind: "builtin", id: "hyprglass" } },
  })
  assert.equal(result.validity, "valid")
  assert.deepEqual(result.effective.colors, {
    source: { kind: "builtin", id: "coastline" },
  })
  assert.equal(
    result.diagnostics.some(
      ({ code, path }) =>
        code === "palette-renamed" && path === "colors.source.id",
    ),
    true,
  )
})

test("invalid Colors intent rejects reload instead of changing the palette", () => {
  for (const colors of [
    { source: { kind: "builtin", id: "unknown" } },
    { source: { kind: "wallpaper" } },
    { source: null },
    false,
  ]) {
    const result = validateConfigDocument({ version: 2, colors })
    assert.equal(result.validity, "invalid", JSON.stringify(colors))
    assert.deepEqual(result.effective.colors, DEFAULT_CONFIG.colors)
    assert.equal(
      result.diagnostics.some(({ code }) => code === "invalid-colors"),
      true,
    )
  }
})

test("Theme defaults preserve current shell styling and glass eligibility", () => {
  const result = validateConfigDocument({ version: 2 })
  assert.deepEqual(result.effective.theme, {
    enabled: true,
    variant: "dark",
    shell: { colors: true, fluidGlass: true },
    applications: { ghostty: { mode: "default" } },
  })
  assert.equal(Object.isFrozen(result.effective.theme), true)
  assert.equal(Object.isFrozen(result.effective.theme.shell), true)
  assert.equal(Object.isFrozen(result.effective.theme.applications), true)
  assert.equal(Object.isFrozen(result.effective.theme.applications.ghostty), true)
})

test("Theme accepts native fallback and independent shell surface intent", () => {
  const result = validateConfigDocument({
    version: 2,
    theme: {
      enabled: false,
      variant: "light",
      shell: { colors: false, fluidGlass: false },
    },
  })
  assert.equal(result.validity, "valid")
  assert.deepEqual(result.effective.theme, {
    enabled: false,
    variant: "light",
    shell: { colors: false, fluidGlass: false },
    applications: { ghostty: { mode: "default" } },
  })
  assert.equal(result.effective.fluidGlass.material.lightMode, true)
})

test("Theme accepts explicit Ghostty color ownership", () => {
  const result = validateConfigDocument({
    version: 2,
    theme: {
      applications: {
        ghostty: { mode: "colors" },
      },
    },
  })
  assert.equal(result.validity, "valid")
  assert.equal(result.effective.theme.applications.ghostty.mode, "colors")
})

test("Theme rejects invalid Ghostty ownership without changing the default", () => {
  for (const ghostty of [false, { mode: "glass" }, { mode: true }]) {
    const result = validateConfigDocument({
      version: 2,
      theme: { applications: { ghostty } },
    })
    assert.equal(result.validity, "invalid", JSON.stringify(ghostty))
    assert.equal(result.effective.theme.applications.ghostty.mode, "default")
  }
})

test("version 1 migration leaves Ghostty under the application default", () => {
  const result = validateConfigDocument({ version: 1 })
  assert.equal(result.validity, "migrated")
  assert.equal(result.effective.theme.applications.ghostty.mode, "default")
})

test("a missing Theme keeps the previous light material intent", () => {
  const result = validateConfigDocument({
    version: 2,
    fluidGlass: { material: { lightMode: true } },
  })
  assert.equal(result.effective.theme.variant, "light")
  assert.equal(result.effective.fluidGlass.material.lightMode, true)
})

test("invalid Theme intent rejects reload instead of changing presentation", () => {
  for (const theme of [
    false,
    { enabled: "yes" },
    { variant: "system" },
    { shell: false },
    { shell: { colors: "yes" } },
    { shell: { fluidGlass: 1 } },
    { applications: false },
    { applications: { ghostty: { mode: "glass" } } },
  ]) {
    const result = validateConfigDocument({ version: 2, theme })
    assert.equal(result.validity, "invalid", JSON.stringify(theme))
    assert.equal(
      result.diagnostics.some(({ code }) => code === "invalid-theme"),
      true,
    )
  }
})

test("recovers malformed version 1 fields while still establishing dash1", () => {
  const result = validateConfigDocument({
    version: 1,
    diagnostics: { level: "verbose" },
    fluidGlass: { enabled: "yes" },
  })

  assert.equal(result.validity, "recovered")
  assert.deepEqual(result.effective.dashPanels, DEFAULT_CONFIG.dashPanels)
  assert.equal(result.effective.version, 2)
  assert.equal(
    result.diagnostics.some(({ code }) => code === "configuration-migrated"),
    true,
  )
})

test("validates the current mandatory primary panel contract", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      nextOrdinal: 3,
      panels: [{
        id: "dash1",
        displayName: "  Work Panel  ",
        enabled: false,
      }],
    },
  })

  assert.equal(result.validity, "valid")
  assert.deepEqual(result.effective.dashPanels, {
    nextOrdinal: 3,
    panels: [{
      id: "dash1",
      displayName: "Work Panel",
      enabled: false,
      anchoring: true,
      edge: "top",
      fluidGlassEnabled: true,
      monitorTarget: { mode: "all" },
      floatingGeometry: {
        margins: { top: 8, right: 12, bottom: 8, left: 12 },
        roundness: 18,
      },
    }],
  })
})

test("defaults a missing schema version 2 target to all monitors", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      nextOrdinal: 2,
      panels: [{
        id: "dash1",
        displayName: "Dash Panel",
        enabled: true,
      }],
    },
  })

  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels[0].monitorTarget,
    { mode: "all" },
  )
  assert.deepEqual(
    result.effective.dashPanels.panels[0].floatingGeometry,
    {
      margins: { top: 8, right: 12, bottom: 8, left: 12 },
      roundness: 18,
    },
  )
  assert.equal(
    result.effective.dashPanels.panels[0].fluidGlassEnabled,
    true,
  )
  assert.equal(result.effective.dashPanels.panels[0].edge, "top")
})

for (const edge of ["top", "bottom", "left", "right"]) {
  test(`accepts the ${edge} Dash Panel edge`, () => {
    const result = validateConfigDocument({
      version: 2,
      dashPanels: {
        panels: [{ id: "dash1", edge }],
      },
    })
    assert.equal(result.validity, "valid")
    assert.equal(result.effective.dashPanels.panels[0].edge, edge)
  })
}

test("rejects an invalid edge instead of silently changing placement", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{ id: "dash1", edge: "upper" }],
    },
  })
  assert.equal(result.validity, "invalid")
  assert.equal(result.effective.dashPanels.panels[0].edge, "top")
  assert.equal(
    result.diagnostics.some(
      ({ code, path }) =>
        code === "invalid-panel-edge" &&
        path === "dashPanels.panels.0.edge",
    ),
    true,
  )
})

for (const [name, input, expected] of [
  ["explicit enabled", true, true],
  ["explicit disabled", false, false],
]) {
  test(`loads ${name} per-panel Fluid Glass`, () => {
    const result = validateConfigDocument({
      version: 2,
      dashPanels: {
        panels: [{
          id: "dash1",
          fluidGlassEnabled: input,
        }],
      },
    })

    assert.equal(result.validity, "valid")
    assert.equal(
      result.effective.dashPanels.panels[0].fluidGlassEnabled,
      expected,
    )
  })
}

test("rejects a non-boolean per-panel Fluid Glass value", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{
        id: "dash1",
        fluidGlassEnabled: "yes",
      }],
    },
  })

  assert.equal(result.validity, "invalid")
  assert.equal(
    result.effective.dashPanels.panels[0].fluidGlassEnabled,
    true,
  )
  assert.equal(
    result.diagnostics.some(
      ({ code, path }) =>
        code === "invalid-panel-fluid-glass" &&
        path === "dashPanels.panels.0.fluidGlassEnabled",
    ),
    true,
  )
})

test("reports unknown panel fields without changing Fluid Glass intent", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{
        id: "dash1",
        fluidGlassEnabled: false,
        materialOverride: "future",
      }],
    },
  })

  assert.equal(result.validity, "valid")
  assert.equal(
    result.effective.dashPanels.panels[0].fluidGlassEnabled,
    false,
  )
  assert.equal(
    result.diagnostics.some(
      ({ code, path }) =>
        code === "unknown-field" &&
        path === "dashPanels.panels.0.materialOverride",
    ),
    true,
  )
})

test("loads four explicit floating margins and uniform roundness", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{
        id: "dash1",
        floatingGeometry: {
          margins: { top: 3, right: 21, bottom: 9, left: 7 },
          roundness: 6,
        },
      }],
    },
  })

  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels[0].floatingGeometry,
    {
      margins: { top: 3, right: 21, bottom: 9, left: 7 },
      roundness: 6,
    },
  )
})

test("defaults missing floating geometry fields independently", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{
        id: "dash1",
        floatingGeometry: {
          margins: { left: 30 },
        },
      }],
    },
  })

  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels[0].floatingGeometry,
    {
      margins: { top: 8, right: 12, bottom: 8, left: 30 },
      roundness: 18,
    },
  )
})

for (const [name, floatingGeometry, path] of [
  [
    "a negative margin",
    { margins: { top: -1 } },
    "dashPanels.panels.0.floatingGeometry.margins.top",
  ],
  [
    "a fractional margin",
    { margins: { right: 1.5 } },
    "dashPanels.panels.0.floatingGeometry.margins.right",
  ],
  [
    "a non-finite margin",
    { margins: { bottom: Number.POSITIVE_INFINITY } },
    "dashPanels.panels.0.floatingGeometry.margins.bottom",
  ],
  [
    "an excessive margin",
    { margins: { left: 1_073_741_802 } },
    "dashPanels.panels.0.floatingGeometry.margins.left",
  ],
  [
    "negative roundness",
    { roundness: -1 },
    "dashPanels.panels.0.floatingGeometry.roundness",
  ],
  [
    "fractional roundness",
    { roundness: 4.5 },
    "dashPanels.panels.0.floatingGeometry.roundness",
  ],
  [
    "roundness beyond half the fixed panel height",
    { roundness: 23 },
    "dashPanels.panels.0.floatingGeometry.roundness",
  ],
]) {
  test(`rejects ${name} so reload cannot replace running geometry`, () => {
    const result = validateConfigDocument({
      version: 2,
      dashPanels: {
        panels: [{
          id: "dash1",
          floatingGeometry,
        }],
      },
    })

    assert.equal(result.validity, "invalid")
    assert.equal(
      result.diagnostics.some(
        ({ code, path: diagnosticPath }) =>
          code === "invalid-floating-geometry" &&
          diagnosticPath === path,
      ),
      true,
    )
  })
}

test("reports unknown floating geometry fields without changing valid intent", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{
        id: "dash1",
        floatingGeometry: {
          margins: {
            top: 2,
            futureSide: 99,
          },
          roundness: 4,
          linked: true,
        },
      }],
    },
  })

  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels[0].floatingGeometry,
    {
      margins: { top: 2, right: 12, bottom: 8, left: 12 },
      roundness: 4,
    },
  )
  assert.deepEqual(
    result.diagnostics
      .filter(({ code }) => code === "unknown-field")
      .map(({ path }) => path)
      .sort(),
    [
      "dashPanels.panels.0.floatingGeometry.linked",
      "dashPanels.panels.0.floatingGeometry.margins.futureSide",
    ],
  )
})

test("normalizes selected connector targeting as a deterministic set", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      nextOrdinal: 2,
      panels: [{
        id: "dash1",
        displayName: "Dash Panel",
        enabled: true,
        monitorTarget: {
          mode: "selected",
          connectors: [" HDMI-A-2 ", "DP-2", "HDMI-A-2"],
        },
      }],
    },
  })

  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels[0].monitorTarget,
    {
      mode: "selected",
      connectors: ["DP-2", "HDMI-A-2"],
    },
  )
  assert.equal(
    result.diagnostics.some(
      ({ code }) => code === "duplicate-monitor-connector",
    ),
    true,
  )
})

test("all-monitor targeting ignores connector names without storing them", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{
        id: "dash1",
        monitorTarget: {
          mode: "all",
          connectors: ["DP-2"],
        },
      }],
    },
  })

  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels[0].monitorTarget,
    { mode: "all" },
  )
  assert.equal(
    result.diagnostics.some(
      ({ code, path }) =>
        code === "ignored-field" &&
        path === "dashPanels.panels.0.monitorTarget.connectors",
    ),
    true,
  )
})

for (const [name, monitorTarget, path] of [
  [
    "an empty selected set",
    { mode: "selected", connectors: [] },
    "dashPanels.panels.0.monitorTarget.connectors",
  ],
  [
    "a missing selected set",
    { mode: "selected" },
    "dashPanels.panels.0.monitorTarget.connectors",
  ],
  [
    "a whitespace-only connector",
    { mode: "selected", connectors: ["  "] },
    "dashPanels.panels.0.monitorTarget.connectors.0",
  ],
  [
    "a malformed connector",
    { mode: "selected", connectors: ["DP-2", 7] },
    "dashPanels.panels.0.monitorTarget.connectors.1",
  ],
  [
    "an unsupported mode",
    { mode: "nearest" },
    "dashPanels.panels.0.monitorTarget.mode",
  ],
]) {
  test(`rejects ${name} without applying an unsafe target fallback`, () => {
    const result = validateConfigDocument({
      version: 2,
      dashPanels: {
        panels: [{
          id: "dash1",
          displayName: "Dash Panel",
          enabled: true,
          monitorTarget,
        }],
      },
    })

    assert.equal(result.validity, "invalid")
    assert.deepEqual(
      result.effective.dashPanels.panels[0].monitorTarget,
      { mode: "all" },
    )
    assert.equal(
      result.diagnostics.some(
        ({ code, path: diagnosticPath }) =>
          code === "invalid-monitor-target" &&
          diagnosticPath === path,
      ),
      true,
    )
  })
}

test("reports unknown monitor-target fields without changing eligibility", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      panels: [{
        id: "dash1",
        monitorTarget: { mode: "selected", connectors: ["DP-2"], future: true },
      }],
    },
  })

  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels[0].monitorTarget,
    { mode: "selected", connectors: ["DP-2"] },
  )
  assert.equal(
    result.diagnostics.some(
      ({ code, path }) =>
        code === "unknown-field" &&
        path === "dashPanels.panels.0.monitorTarget.future",
    ),
    true,
  )
})

test("recovers safely for an empty panel collection", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: { nextOrdinal: 2, panels: [] },
  })
  assert.equal(result.validity, "recovered")
  assert.deepEqual(result.effective.dashPanels, DEFAULT_CONFIG.dashPanels)
  assert.equal(
    result.diagnostics.some(
      ({ code }) => code === "invalid-panel-collection",
    ),
    true,
  )
})

test("a collection holds several panels", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      nextOrdinal: 3,
      panels: [
        { id: "dash1", displayName: "Dash Panel", enabled: true },
        { id: "dash2", displayName: "Dash Panel 2", enabled: true },
      ],
    },
  })
  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels.map(({ id }) => id),
    ["dash1", "dash2"],
  )
})

test("a lost primary is restored without discarding the others", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      nextOrdinal: 3,
      panels: [{ id: "dash2", displayName: "Dash Panel 2", enabled: true }],
    },
  })
  assert.equal(result.validity, "recovered")
  // The default primary leads; the valid record the file DID have survives.
  assert.deepEqual(
    result.effective.dashPanels.panels.map(({ id }) => id),
    ["dash1", "dash2"],
  )
  assert.equal(
    result.diagnostics.some(({ code }) => code === "invalid-primary-panel"),
    true,
  )
})

test("one bad panel record costs itself, never the collection", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      nextOrdinal: 4,
      panels: [
        { id: "dash1", displayName: "Dash Panel", enabled: true },
        "garbage",
        { id: "dash3", displayName: "Third", enabled: true },
      ],
    },
  })
  assert.equal(result.validity, "recovered")
  assert.deepEqual(
    result.effective.dashPanels.panels.map(({ id }) => id),
    ["dash1", "dash3"],
  )
})

test("a duplicate panel id keeps its first occurrence", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      nextOrdinal: 3,
      panels: [
        { id: "dash1", displayName: "First", enabled: true },
        { id: "dash1", displayName: "Second", enabled: true },
      ],
    },
  })
  assert.equal(result.validity, "recovered")
  assert.equal(result.effective.dashPanels.panels.length, 1)
  assert.equal(result.effective.dashPanels.panels[0].displayName, "First")
})

test("recovers invalid panel fields independently", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      nextOrdinal: 1,
      panels: [{
        id: "dash1",
        displayName: "   ",
        enabled: "yes",
      }],
    },
  })

  assert.equal(result.validity, "recovered")
  assert.deepEqual(result.effective.dashPanels, DEFAULT_CONFIG.dashPanels)
  assert.deepEqual(
    result.diagnostics
      .filter(({ code }) => code === "invalid-field")
      .map(({ path }) => path)
      .sort(),
    [
      "dashPanels.nextOrdinal",
      "dashPanels.panels.0.displayName",
      "dashPanels.panels.0.enabled",
    ],
  )
})

test("animations default on and recover field-by-field", () => {
  const absent = validateConfigDocument({ version: 2 })
  assert.deepEqual(absent.effective.animations, {
    enabled: true,
    durationMs: 400,
  })
  assert.equal(absent.validity, "valid")

  const bad = validateConfigDocument({
    version: 2,
    animations: { enabled: "yes", durationMs: 5000 },
  })
  assert.deepEqual(bad.effective.animations, {
    enabled: true,
    durationMs: 400,
  })
  assert.equal(bad.validity, "recovered")
  assert.equal(
    bad.diagnostics.filter(
      ({ path }) =>
        path === "animations.enabled" || path === "animations.durationMs",
    ).length,
    2,
  )

  const short = validateConfigDocument({
    version: 2,
    animations: { durationMs: 99 },
  })
  assert.equal(short.effective.animations.durationMs, 400)
  assert.equal(short.validity, "recovered")
})

test("panel anchoring recovers to on when malformed", () => {
  const result = validateConfigDocument({
    version: 2,
    dashPanels: {
      nextOrdinal: 2,
      panels: [{ id: "dash1", anchoring: "never" }],
    },
  })
  assert.equal(result.effective.dashPanels.panels[0].anchoring, true)
  assert.equal(result.validity, "recovered")
  assert.equal(
    result.diagnostics.some(
      ({ path }) => path === "dashPanels.panels.0.anchoring",
    ),
    true,
  )
})
