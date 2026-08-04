import assert from "node:assert/strict"
import test from "node:test"

import {
  LEGACY_GO_MODULE,
  classifyLegacyInstallation,
  formatLegacyReport,
  parseUnitExecStart,
  resolveExecutableFromPath,
} from "../scripts/lib/legacy-installation.mjs"

function cleanFacts() {
  return {
    pathExecutable: null,
    localExecutable: { exists: false, path: "/fake/usr/local/bin/hgs" },
    usrExecutable: {
      exists: false,
      legacyGo: false,
      path: "/fake/usr/bin/hgs",
    },
    userUnit: { status: "missing", path: "/fake/home/user/hgs.service" },
    systemUnit: { exists: false },
    service: { activeState: "inactive", unitFileState: "disabled" },
  }
}

test("reports no collision for an empty fixture", () => {
  const report = classifyLegacyInstallation(cleanFacts())
  assert.equal(report.classification, "none")
})

test("confirms a statically identified legacy Go executable", () => {
  const facts = cleanFacts()
  facts.localExecutable = {
    exists: true,
    legacyGo: true,
    module: LEGACY_GO_MODULE,
    path: "/fake/usr/local/bin/hgs",
  }

  const report = classifyLegacyInstallation(facts)
  assert.equal(report.classification, "confirmed")
  assert.equal(
    report.findings.some(({ code }) => code === "legacy-go-binary"),
    true,
  )
})

test("reports the former PATH command without executing the candidate", () => {
  const facts = cleanFacts()
  facts.pathExecutable = "/fake/opt/bin/hgs"

  const report = classifyLegacyInstallation(facts)
  assert.equal(report.classification, "possible")
  assert.equal(
    report.findings.some(({ code }) => code === "legacy-path-executable"),
    true,
  )
})

test("reports a user unit using the former service name", () => {
  const facts = cleanFacts()
  facts.userUnit = {
    status: "readable",
    path: "/fake/home/user/.config/systemd/user/hgs.service",
    execStart: parseUnitExecStart("[Service]\nExecStart=/fake/old/hgs run --session\n"),
  }

  const report = classifyLegacyInstallation(facts)
  assert.equal(report.classification, "possible")
  assert.equal(
    report.findings.some(({ code }) => code === "legacy-user-unit"),
    true,
  )
})

test("reports a user unit even when it invokes /usr/bin/hgs", () => {
  const facts = cleanFacts()
  facts.pathExecutable = "/usr/bin/hgs"
  facts.usrExecutable = {
    exists: true,
    legacyGo: false,
    path: "/usr/bin/hgs",
  }
  facts.userUnit = {
    status: "readable",
    path: "/fake/home/user/.config/systemd/user/hgs.service",
    execStart: parseUnitExecStart("[Service]\nExecStart=/usr/bin/hgs\n"),
  }

  const report = classifyLegacyInstallation(facts)
  assert.equal(report.classification, "possible")
  assert.equal(
    report.findings.some(({ code }) => code === "legacy-user-unit"),
    true,
  )
})

test("confirms a legacy Go executable installed in /usr/bin", () => {
  const facts = cleanFacts()
  facts.pathExecutable = "/usr/bin/hgs"
  facts.usrExecutable = {
    exists: true,
    legacyGo: true,
    module: LEGACY_GO_MODULE,
    path: "/usr/bin/hgs",
  }

  const report = classifyLegacyInstallation(facts)
  assert.equal(report.classification, "confirmed")
  assert.equal(
    report.findings.some(({ code }) => code === "legacy-usr-go-binary"),
    true,
  )
})

test("reports an installed unit using the former service name", () => {
  const facts = cleanFacts()
  facts.systemUnit = {
    exists: true,
    status: "readable",
    path: "/fake/usr/lib/systemd/user/hgs.service",
    execStart: parseUnitExecStart("[Service]\nExecStart=/fake/old/hgs\n"),
  }

  const report = classifyLegacyInstallation(facts)
  assert.equal(report.classification, "possible")
  assert.equal(
    report.findings.some(({ code }) => code === "legacy-system-unit"),
    true,
  )
})

test("reports /usr/bin/hgs as a former installed system unit", () => {
  const facts = cleanFacts()
  facts.systemUnit = {
    exists: true,
    status: "readable",
    path: "/fake/usr/lib/systemd/user/hgs.service",
    execStart: parseUnitExecStart("[Service]\nExecStart=/usr/bin/hgs\n"),
  }

  assert.equal(classifyLegacyInstallation(facts).classification, "possible")
})

test("reports unreadable and malformed user units", () => {
  for (const userUnit of [
    {
      status: "unreadable",
      path: "/fake/home/user/hgs.service",
      detail: "permission denied",
    },
    {
      status: "readable",
      path: "/fake/home/user/hgs.service",
      execStart: parseUnitExecStart("[Service]\nRestart=on-failure\n"),
    },
  ]) {
    const facts = cleanFacts()
    facts.userUnit = userUnit
    assert.equal(classifyLegacyInstallation(facts).classification, "possible")
  }
})

test("distinguishes active and inactive legacy-service diagnostics", () => {
  const activeFacts = cleanFacts()
  activeFacts.localExecutable = {
    exists: true,
    legacyGo: true,
    module: LEGACY_GO_MODULE,
    path: "/fake/usr/local/bin/hgs",
  }
  activeFacts.service.activeState = "active"

  const inactiveFacts = structuredClone(activeFacts)
  inactiveFacts.service.activeState = "inactive"

  const active = classifyLegacyInstallation(activeFacts)
  const inactive = classifyLegacyInstallation(inactiveFacts)
  assert.equal(
    active.findings.some(({ code }) => code === "legacy-service-active"),
    true,
  )
  assert.equal(
    inactive.findings.some(({ code }) => code === "legacy-service-active"),
    false,
  )
})

test("parses quoted ExecStart values and resets", () => {
  const parsed = parseUnitExecStart(
    "[Service]\nExecStart=/old/hgs\nExecStart=\nExecStart=\"/usr/bin/hgs\" status\n",
  )
  assert.deepEqual(parsed, {
    status: "ok",
    value: '"/usr/bin/hgs" status',
    executable: "/usr/bin/hgs",
  })
})

test("resolves an executable from an injected fake PATH", () => {
  const checked = []
  const resolved = resolveExecutableFromPath(
    "/fake/local/bin:/fake/usr/bin",
    (path) => {
      checked.push(path)
      return path === "/fake/usr/bin/hgs"
    },
  )
  assert.equal(resolved, "/fake/usr/bin/hgs")
  assert.deepEqual(checked, ["/fake/local/bin/hgs", "/fake/usr/bin/hgs"])
})

test("formats actionable read-only remediation guidance", () => {
  const facts = cleanFacts()
  facts.pathExecutable = "/fake/old/hgs"
  const output = formatLegacyReport(classifyLegacyInstallation(facts))
  assert.match(output, /possible legacy HyprGlassShell installation/)
  assert.match(output, /No files, processes, or services were changed/)
})
