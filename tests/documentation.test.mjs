import assert from "node:assert/strict"
import {
  existsSync,
  lstatSync,
  readFileSync,
  readdirSync,
} from "node:fs"
import { dirname, extname, join, relative, resolve } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

import { routeRequest } from "../src/application/requests.ts"
import { DEFAULT_CONFIG } from "../src/config/defaults.ts"
import { validateConfigDocument } from "../src/config/validation.ts"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))
const wikiRoot = join(projectRoot, "docs", "wiki")
const wikiIndex = join(wikiRoot, "index.md")
const requiredWikiFiles = [
  "index.md",
  "getting-started/index.md",
  "shell/index.md",
  "shell/bar.md",
  "concepts/index.md",
  "configuration/index.md",
  "settings/index.md",
  "appearance/fluid-glass.md",
  "command-line/index.md",
  "troubleshooting/index.md",
  "reference/index.md",
]
const excludedProjectDirectories = new Set([
  ".generated",
  ".git",
  "@girs",
  "build",
  "node_modules",
])

function walkFiles(root) {
  const files = []
  for (const entry of readdirSync(root, { withFileTypes: true })) {
    const path = join(root, entry.name)
    if (entry.isDirectory()) {
      files.push(...walkFiles(path))
    } else if (entry.isFile()) {
      files.push(path)
    }
  }
  return files
}

function walkProjectFiles(root) {
  const files = []
  for (const entry of readdirSync(root, { withFileTypes: true })) {
    if (entry.isDirectory() && excludedProjectDirectories.has(entry.name)) {
      continue
    }
    const path = join(root, entry.name)
    if (entry.isDirectory()) {
      files.push(...walkProjectFiles(path))
    } else if (entry.isFile()) {
      files.push(path)
    }
  }
  return files
}

function markdownLinks(path) {
  const contents = readFileSync(path, "utf8")
  return [...contents.matchAll(/\[[^\]]+\]\(([^)]+)\)/g)].map(
    ([, target]) => target,
  )
}

function localMarkdownTarget(source, target) {
  if (
    target.startsWith("#") ||
    /^[a-z][a-z0-9+.-]*:/i.test(target)
  ) {
    return null
  }
  const path = target.split("#", 1)[0]
  return resolve(dirname(source), decodeURIComponent(path))
}

test("keeps one linked wiki documentation tree", () => {
  const docsEntries = readdirSync(join(projectRoot, "docs")).sort()
  assert.deepEqual(docsEntries, ["wiki"])
  assert.equal(lstatSync(wikiRoot).isSymbolicLink(), false)

  const actual = walkFiles(wikiRoot)
    .map((path) => relative(wikiRoot, path))
    .sort()
  assert.deepEqual(actual, [...requiredWikiFiles].sort())

  const markdown = walkProjectFiles(projectRoot)
    .filter((path) => extname(path) === ".md")
    .map((path) => relative(projectRoot, path))
    .sort()
  assert.deepEqual(markdown, [
    "README.md",
    ...requiredWikiFiles.map((path) => `docs/wiki/${path}`).sort(),
  ])

  const readme = readFileSync(join(projectRoot, "README.md"), "utf8")
  assert.match(
    readme,
    /\[HyprShelld Wiki\]\(docs\/wiki\/index\.md\)/,
  )
})

test("resolves wiki links and keeps every page reachable", () => {
  const markdownFiles = walkFiles(wikiRoot).filter(
    (path) => extname(path) === ".md",
  )
  const graph = new Map(markdownFiles.map((path) => [path, []]))

  for (const source of markdownFiles) {
    for (const target of markdownLinks(source)) {
      const resolved = localMarkdownTarget(source, target)
      if (!resolved) continue
      assert.equal(
        existsSync(resolved),
        true,
        `${relative(projectRoot, source)} links to missing ${target}`,
      )
      if (graph.has(resolved)) graph.get(source).push(resolved)
    }
  }

  const reachable = new Set([wikiIndex])
  const pending = [wikiIndex]
  while (pending.length > 0) {
    const source = pending.pop()
    for (const target of graph.get(source) ?? []) {
      if (reachable.has(target)) continue
      reachable.add(target)
      pending.push(target)
    }
  }

  assert.deepEqual(
    [...reachable].sort(),
    [...graph.keys()].sort(),
    "every wiki page must be reachable from the wiki index",
  )
})

test("contains no internal-documentation references or private paths", () => {
  const projectDocs = [
    join(projectRoot, "README.md"),
    ...walkFiles(wikiRoot),
  ]
  const forbidden = [
    /docs\/architecture\//,
    /docs\/development\.md/,
    /docs\/design\//,
    /tests\/runtime\/README\.md/,
    /CoastLineSec\/agents\//,
    /\/home\/james\//,
    /\bADR\s+\d+/,
  ]

  for (const path of projectDocs) {
    const contents = readFileSync(path, "utf8")
    for (const pattern of forbidden) {
      assert.doesNotMatch(
        contents,
        pattern,
        `${relative(projectRoot, path)} contains internal material`,
      )
    }
    assert.doesNotMatch(contents, /owner-token|session[_-]?token|password\s*[:=]/i)
  }
})

test("documents the implemented configuration schema and defaults", () => {
  const page = readFileSync(
    join(wikiRoot, "configuration", "index.md"),
    "utf8",
  )
  const block = page.match(/```json\n([\s\S]*?)\n```/)
  assert.ok(block, "configuration page must contain a JSON example")
  const example = JSON.parse(block[1])

  assert.deepEqual(example, DEFAULT_CONFIG)
  const result = validateConfigDocument(example)
  assert.equal(result.validity, "valid")
  assert.deepEqual(result.effective, DEFAULT_CONFIG)
})

test("documents the active Fluid Glass setting without exposing credentials", () => {
  const page = readFileSync(
    join(wikiRoot, "appearance", "fluid-glass.md"),
    "utf8",
  )
  const block = page.match(/```json\n([\s\S]*?)\n```/)
  assert.ok(block, "Fluid Glass page must contain a JSON example")
  const example = JSON.parse(block[1])
  const result = validateConfigDocument(example)
  assert.equal(result.validity, "valid")
  assert.equal(result.effective.fluidGlass.enabled, true)
  assert.deepEqual(
    result.effective.fluidGlass.material,
    DEFAULT_CONFIG.fluidGlass.material,
  )
  assert.doesNotMatch(page, /owner-token|session[_-]?token|password\s*[:=]/i)
})

test("documents only the implemented Dash Panel contract", () => {
  const page = readFileSync(
    join(wikiRoot, "shell", "bar.md"),
    "utf8",
  )
  assert.match(
    page,
    /monitors selected by its configuration/i,
  )
  assert.match(page, /workspace unavailable/i)
  assert.match(page, /hyprshelld:dash:dash1:<output-id>/)
  assert.match(page, /all monitors are selected by default/i)
  assert.match(page, /defaults to the top edge/i)
  assert.match(page, /bottom,\s+left, or right edge/i)
  assert.match(page, /Left, Center, and Right/i)
  assert.match(page, /Top, Center, and\s+Bottom/i)
  assert.match(page, /explicit set of connector names/i)
  assert.match(page, /remain configured while\s+disconnected/i)
  assert.match(page, /does not move the panel to another\s+monitor/i)
  assert.match(page, /end region is structurally present but empty/i)
  assert.match(page, /Vertical panels keep text upright/i)
  assert.match(page, /compact rows within the panel\s+thickness/i)
  assert.match(page, /read-only/i)
  assert.match(page, /12 logical pixels of space at each side/i)
  assert.match(page, /8\s+logical pixels above and below/i)
  assert.match(page, /reserves 60 logical pixels/i)
  assert.match(
    page,
    /floating margin and the\s+uniform roundness can be changed/i,
  )
  assert.match(page, /fluidGlassEnabled/)
  assert.match(page, /complete neutral material/i)
  assert.match(page, /all four shell-owned margins become zero/i)
  assert.match(page, /all four corners become square/i)
  assert.match(
    page,
    /exclusive area becomes exactly the 44-pixel panel thickness/i,
  )
  assert.match(page, /fullscreen mode does not use attached panel geometry/i)
  assert.match(page, /gaps_out/)
  assert.doesNotMatch(
    page,
    /multiple bars|system tray|audio control|network control/i,
  )
})

test("documents a valid custom floating geometry", () => {
  const page = readFileSync(
    join(wikiRoot, "configuration", "index.md"),
    "utf8",
  )
  const blocks = [...page.matchAll(/```json\n([\s\S]*?)\n```/g)]
  assert.equal(blocks.length >= 3, true)
  const custom = JSON.parse(blocks[2][1])
  const result = validateConfigDocument(custom)

  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels[0].floatingGeometry,
    {
      margins: { top: 10, right: 25, bottom: 6, left: 18 },
      roundness: 12,
    },
  )
  assert.equal(result.effective.dashPanels.panels[0].edge, "right")
  assert.match(page, /Margins always name physical monitor sides/i)
  assert.match(page, /attached panel remains\s+full-span and square/i)
  assert.match(page, /resolvedFloatingGeometry/)
})

test("documents a valid selected-monitor configuration", () => {
  const page = readFileSync(
    join(wikiRoot, "configuration", "index.md"),
    "utf8",
  )
  const blocks = [...page.matchAll(/```json\n([\s\S]*?)\n```/g)]
  assert.equal(blocks.length >= 2, true)
  const selected = JSON.parse(blocks[1][1])
  const result = validateConfigDocument(selected)

  assert.equal(result.validity, "valid")
  assert.deepEqual(
    result.effective.dashPanels.panels[0].monitorTarget,
    {
      mode: "selected",
      connectors: ["DP-2", "HDMI-A-2"],
    },
  )
})

test("documents a valid per-panel Fluid Glass override", () => {
  const page = readFileSync(
    join(wikiRoot, "configuration", "index.md"),
    "utf8",
  )
  const blocks = [...page.matchAll(/```json\n([\s\S]*?)\n```/g)]
  const override = blocks
    .map((block) => JSON.parse(block[1]))
    .find((example) =>
      example.dashPanels?.panels?.[0]?.fluidGlassEnabled === false
    )
  assert.ok(override)

  const result = validateConfigDocument(override)
  assert.equal(result.validity, "valid")
  assert.equal(result.effective.fluidGlass.enabled, true)
  assert.equal(
    result.effective.dashPanels.panels[0].fluidGlassEnabled,
    false,
  )
})

test("documents exactly the implemented local commands", () => {
  const page = readFileSync(
    join(wikiRoot, "command-line", "index.md"),
    "utf8",
  )
  const documented = [...page.matchAll(/^## `([^`]+)`$/gm)]
    .map(([, command]) => command)
    .sort()
  const expected = [
    "component restart",
    "ping",
    "quit",
    "reload",
    "settings",
    "status",
  ]
  assert.deepEqual(documented, expected)

  for (const command of expected.filter((value) => value !== "component restart")) {
    assert.equal(
      routeRequest([command], {}).exitCode,
      0,
      `${command} must remain implemented`,
    )
  }
  assert.equal(
    routeRequest(["component", "restart", "dash"], {
      components: [{
        id: "dash",
        kind: "presentation",
        state: "operational",
        restarts: 0,
        lastExitStatus: null,
        lastFailureCode: null,
        desiredConfigurationGeneration: 1,
        appliedConfigurationGeneration: 1,
        protocolVersion: 1,
        nextRestartDelayMs: null,
      }],
    }).exitCode,
    0,
  )
  assert.equal(
    routeRequest(["not-a-command"], {}).exitCode,
    2,
  )
})
