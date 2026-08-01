import assert from "node:assert/strict"
import test from "node:test"

import {
  evaluateEnvironment,
  formatEnvironmentReport,
  parseVersion,
} from "../scripts/lib/development-environment.mjs"

function validFacts() {
  return {
    commands: {
      node: { available: true, version: "v22.22.2" },
      npm: { available: true, version: "10.9.4" },
      ags: { available: true, version: "ags version 3.1.0" },
      gjs: { available: true, version: "gjs 1.88.1" },
    },
    native: {
      gtk4: { available: true, version: "4.22.4" },
      gtk4LayerShell: { available: true, version: "1.3.0" },
      libadwaita: { available: true, version: "1.9.2" },
    },
    metadata: {
      ags: { available: true, path: "/system/ags/package.json", version: "3.1.2" },
      gnim: { available: true, path: "/system/gnim/package.json", version: "1.9.1" },
    },
    links: {
      ags: { status: "ok", detail: "ags link is current" },
      gnim: { status: "ok", detail: "gnim link is current" },
    },
    girNamespaces: {
      "Astal-4.0": { available: true, detail: "Astal-4.0" },
      "GLibUnix-2.0": { available: true, detail: "GLibUnix-2.0" },
      "GioUnix-2.0": { available: true, detail: "GioUnix-2.0" },
    },
    npmPackages: { missing: [], mismatched: [] },
    generated: { missing: [], stale: [] },
  }
}

test("accepts the supported development baseline", () => {
  const report = evaluateEnvironment(validFacts())
  assert.equal(report.ok, true)
  assert.equal(report.checks.some(({ status }) => status === "error"), false)
})

test("classifies a missing executable as a missing dependency", () => {
  const facts = validFacts()
  facts.commands.ags = { available: false, detail: "not found in PATH" }

  const report = evaluateEnvironment(facts)
  assert.equal(report.ok, false)
  assert.deepEqual(
    report.checks.find(({ id }) => id === "ags"),
    {
      id: "ags",
      label: "AGS",
      status: "error",
      classification: "missing-dependency",
      detail: "not found in PATH",
    },
  )
})

test("rejects an unsupported AGS major version", () => {
  const facts = validFacts()
  facts.commands.ags.version = "ags version 4.0.0"

  const report = evaluateEnvironment(facts)
  const check = report.checks.find(({ id }) => id === "ags-version")
  assert.equal(report.ok, false)
  assert.equal(check.classification, "unsupported-version")
})

test("rejects a broken generated package link", () => {
  const facts = validFacts()
  facts.links.gnim = {
    status: "stale",
    detail: "gnim resolves to an obsolete package root",
  }

  const report = evaluateEnvironment(facts)
  const check = report.checks.find(({ id }) => id === "gnim-link")
  assert.equal(report.ok, false)
  assert.equal(check.classification, "broken-generated-link")
})

test("rejects missing required package metadata", () => {
  const facts = validFacts()
  facts.metadata.ags = {
    available: false,
    detail: "package.json is missing",
  }

  const report = evaluateEnvironment(facts)
  const check = report.checks.find(({ id }) => id === "ags-metadata")
  assert.equal(report.ok, false)
  assert.equal(check.classification, "missing-package-metadata")
})

test("rejects an unsupported Gnim package version", () => {
  const facts = validFacts()
  facts.metadata.gnim.version = "1.8.9"

  const report = evaluateEnvironment(facts)
  const check = report.checks.find(({ id }) => id === "gnim-metadata")
  assert.equal(report.ok, false)
  assert.equal(check.classification, "unsupported-version")
})

test("rejects missing generated declarations with bootstrap guidance", () => {
  const facts = validFacts()
  facts.generated.missing = [".generated/types/ags/gtk4/index.d.ts"]

  const report = evaluateEnvironment(facts)
  const check = report.checks.find(({ id }) => id === "generated-declarations")
  assert.equal(report.ok, false)
  assert.equal(check.classification, "missing-generated-declarations")
  assert.match(check.detail, /npm run bootstrap/)
})

test("rejects declarations generated for a stale system package", () => {
  const facts = validFacts()
  facts.generated.stale = ["declarations target AGS 3.0.0"]

  const report = evaluateEnvironment(facts)
  const check = report.checks.find(({ id }) => id === "generated-declarations")
  assert.equal(report.ok, false)
  assert.equal(check.classification, "stale-generated-declarations")
  assert.match(check.detail, /npm run bootstrap/)
})

test("missing libadwaita fails the environment", () => {
  // Required rather than optional since the Settings application is built on
  // it. A warning here would let a checkout reach the build step and fail
  // there instead, with a worse message.
  const facts = validFacts()
  facts.native.libadwaita = { available: false, detail: "not installed" }

  const report = evaluateEnvironment(facts)
  const check = report.checks.find(({ id }) => id === "libadwaita")
  assert.equal(report.ok, false)
  assert.equal(check.status, "error")
  assert.equal(check.classification, "missing-dependency")
})

test("formats classified diagnostics without stack output", () => {
  const facts = validFacts()
  facts.commands.node = { available: false, detail: "not found in PATH" }
  const output = formatEnvironmentReport(evaluateEnvironment(facts))

  assert.match(output, /^HyprGlassShell development environment is not ready\./)
  assert.match(output, /\[ERROR\] Node\.js: not found in PATH/)
  assert.doesNotMatch(output, /\bat\s+\S+\.mjs:\d+/)
})

test("parses tool version strings with prefixes", () => {
  assert.deepEqual(parseVersion("ags version 3.1.0"), {
    major: 3,
    minor: 1,
    patch: 0,
    text: "3.1.0",
  })
})
