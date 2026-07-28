import assert from "node:assert/strict"
import test from "node:test"

import { ConfigService } from "../src/config/ConfigService.ts"
import { DEFAULT_CONFIG } from "../src/config/defaults.ts"
import { resolveConfigPath } from "../src/config/paths.ts"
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
    config: new ConfigService("/config/hgs.json", fileSystem, diagnostics),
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
    "/tmp/config/hyprglassshell/config.json",
  )
})

test("falls back to HOME when XDG_CONFIG_HOME is absent", () => {
  assert.equal(
    resolveConfigPath({ HOME: "/home/example" }),
    "/home/example/.config/hyprglassshell/config.json",
  )
  assert.throws(() => resolveConfigPath({}), /HOME is unavailable/)
})

test("uses defaults without writing when the file is missing", async () => {
  const { config, fileSystem, records } = serviceFor({ status: "missing" })
  const result = await config.load()
  assert.equal(result.validity, "defaults")
  assert.deepEqual(result.effective, DEFAULT_CONFIG)
  assert.deepEqual(fileSystem.paths, ["/config/hgs.json"])
  assert.equal(records[0].code, "config-missing")
})

test("loads and freezes a valid configuration", async () => {
  const document = {
    version: 1,
    diagnostics: { level: "debug" },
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
  }
  const { config } = serviceFor({
    status: "found",
    content: JSON.stringify(document),
  })
  const result = await config.load()
  assert.equal(result.validity, "valid")
  assert.deepEqual(result.effective, {
    version: 1,
    diagnostics: { level: "debug" },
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
  })
  assert.equal(Object.isFrozen(result.effective), true)
  assert.equal(Object.isFrozen(result.effective.fluidGlass.material), true)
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

test("rejects unsupported future and unmigrated older versions", () => {
  const future = validateConfigDocument({ version: 2 })
  assert.equal(future.validity, "unsupported")
  assert.equal(future.diagnostics[0].code, "unsupported-version")

  const older = validateConfigDocument({ version: 0 })
  assert.equal(older.validity, "invalid")
  assert.equal(older.diagnostics[0].code, "migration-required")
})

test("recovers invalid fields independently and reports unknown keys", () => {
  const result = validateConfigDocument({
    version: 1,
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

  assert.equal(result.validity, "valid")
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
    content: '{"version":1}',
  })
  await config.load()
  assert.deepEqual(fileSystem.paths, ["/config/hgs.json"])
})
