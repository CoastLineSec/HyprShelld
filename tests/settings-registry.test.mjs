import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))

import {
  sidebarRows,
  validateSettingsRegistry,
} from "../src/settings/registry.ts"
import {
  SETTINGS_GROUPS,
  SETTINGS_PAGES,
} from "../src/settings/pages/descriptors.ts"

const groups = [
  { id: "shell", title: "Shell" },
  { id: "system", title: "System" },
]
const pages = [
  { id: "overview", title: "Overview", group: "shell", iconName: "a" },
  { id: "about", title: "About", group: "system", iconName: "b" },
]

test("the shipped registry is valid", () => {
  const result = validateSettingsRegistry(SETTINGS_PAGES.length ? SETTINGS_GROUPS : [], SETTINGS_PAGES)
  assert.deepEqual(result.problems, [])
  assert.equal(result.ok, true)
})

test("every shipped page belongs to a declared group", () => {
  const declared = new Set(SETTINGS_GROUPS.map(({ id }) => id))
  for (const page of SETTINGS_PAGES) {
    assert.equal(declared.has(page.group), true, `${page.id} has no group`)
  }
})

test("rejects a page whose group was never declared", () => {
  const result = validateSettingsRegistry(groups, [
    ...pages,
    { id: "orphan", title: "Orphan", group: "nowhere", iconName: "c" },
  ])
  assert.equal(result.ok, false)
  assert.equal(result.problems[0].code, "unknown-group")
  assert.match(result.problems[0].message, /nowhere/)
})

test("rejects duplicate page ids", () => {
  const result = validateSettingsRegistry(groups, [
    ...pages,
    { id: "overview", title: "Repeat", group: "shell", iconName: "c" },
  ])
  assert.equal(result.ok, false)
  assert.equal(result.problems[0].code, "duplicate-page-id")
})

test("rejects ids that are not stable identifiers", () => {
  for (const id of ["", "Overview", "over view", "over_view", "-lead"]) {
    const result = validateSettingsRegistry(groups, [
      { id, title: "Any", group: "shell", iconName: "c" },
    ])
    assert.equal(result.ok, false, `${JSON.stringify(id)} was accepted`)
  }
})

test("rejects an empty title or icon", () => {
  assert.equal(
    validateSettingsRegistry(groups, [
      { id: "blank", title: "  ", group: "shell", iconName: "c" },
    ]).ok,
    false,
  )
  assert.equal(
    validateSettingsRegistry(groups, [
      { id: "blank", title: "Blank", group: "shell", iconName: "" },
    ]).ok,
    false,
  )
})

test("rejects a registry with no pages at all", () => {
  const result = validateSettingsRegistry(groups, [])
  assert.equal(result.ok, false)
  assert.equal(result.problems[0].code, "empty-registry")
})

test("the sidebar is flat, with a heading per non-empty group", () => {
  assert.deepEqual(
    sidebarRows(groups, pages).map((row) =>
      row.kind === "heading" ? `# ${row.title}` : row.page.id,
    ),
    ["# Shell", "overview", "# System", "about"],
  )
})

test("a group with no pages contributes no heading", () => {
  const rows = sidebarRows(
    [...groups, { id: "empty", title: "Empty" }],
    pages,
  )
  assert.equal(
    rows.some((row) => row.kind === "heading" && row.title === "Empty"),
    false,
  )
})

test("every declared page has a view registered for it", () => {
  // A descriptor without a factory renders an error page at runtime rather
  // than a blank one, but the mismatch should never reach a user. The
  // factory table imports GTK, so match on source rather than importing it.
  const source = readFileSync(
    join(projectRoot, "src", "settings", "pages", "index.ts"),
    "utf8",
  )
  const factories = source.slice(
    source.indexOf("FACTORIES"),
    source.indexOf("export function buildPage"),
  )
  for (const page of SETTINGS_PAGES) {
    assert.match(
      factories,
      new RegExp(`\\b${page.id}:`),
      `no view is registered for the "${page.id}" page`,
    )
  }
})
