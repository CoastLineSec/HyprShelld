import { delimiter } from "node:path"

export const LEGACY_GO_MODULE = "github.com/CoastLineSec/HyprGlassShell/core/cmd/hgs"

export function parseUnitExecStart(content) {
  if (typeof content !== "string") {
    return { status: "unreadable", detail: "unit content is unavailable" }
  }

  const values = []
  for (const line of content.split(/\r?\n/)) {
    const match = line.match(/^\s*ExecStart\s*=\s*(.*?)\s*$/)
    if (!match) {
      continue
    }
    if (match[1] === "") {
      values.length = 0
    } else {
      values.push(match[1])
    }
  }

  if (values.length === 0) {
    return { status: "malformed", detail: "unit has no usable ExecStart" }
  }

  const value = values[values.length - 1]
  const executableMatch = value.match(/^\s*(?:"([^"]+)"|'([^']+)'|(\S+))/)
  if (!executableMatch) {
    return { status: "malformed", detail: `could not parse ExecStart=${value}` }
  }

  return {
    status: "ok",
    value,
    executable: executableMatch[1] ?? executableMatch[2] ?? executableMatch[3],
  }
}

export function resolveExecutableFromPath(pathValue, isExecutable) {
  for (const directory of String(pathValue ?? "").split(delimiter)) {
    if (!directory) {
      continue
    }
    const candidate = `${directory.replace(/\/$/, "")}/hgs`
    if (isExecutable(candidate)) {
      return candidate
    }
  }
  return null
}

export function classifyLegacyInstallation(facts) {
  const findings = []
  let severity = "none"

  function add(level, code, detail) {
    findings.push({ level, code, detail })
    if (level === "confirmed") {
      severity = "confirmed"
    } else if (level === "possible" && severity === "none") {
      severity = "possible"
    }
  }

  const local = facts.localExecutable ?? { exists: false }
  if (local.exists && local.legacyGo) {
    add(
      "confirmed",
      "legacy-go-binary",
      `${local.path} contains Go module ${local.module}`,
    )
  } else if (local.exists) {
    add(
      "possible",
      "unidentified-local-binary",
      `${local.path} exists but was not identified as the current AGS bundle`,
    )
  }

  const pathExecutable = facts.pathExecutable
  if (pathExecutable && pathExecutable !== "/usr/bin/hgs") {
    add(
      local.legacyGo && pathExecutable === local.path ? "confirmed" : "possible",
      "path-shadowing",
      `PATH resolves hgs to ${pathExecutable}, ahead of the planned /usr/bin/hgs`,
    )
  }

  const userUnit = facts.userUnit ?? { status: "missing" }
  if (userUnit.status === "unreadable" || userUnit.status === "malformed") {
    add(
      "possible",
      "uninspectable-user-unit",
      `${userUnit.path}: ${userUnit.detail}`,
    )
  } else if (userUnit.status === "readable") {
    const execStart = userUnit.execStart
    if (execStart.status !== "ok") {
      add(
        "possible",
        "malformed-user-unit",
        `${userUnit.path}: ${execStart.detail}`,
      )
    } else if (execStart.executable !== "/usr/bin/hgs") {
      const confirmed =
        local.legacyGo && execStart.executable === local.path
      add(
        confirmed ? "confirmed" : "possible",
        "user-unit-shadowing",
        `${userUnit.path} overrides the packaged unit with ExecStart=${execStart.value}`,
      )
    } else {
      findings.push({
        level: "info",
        code: "compatible-user-unit",
        detail: `${userUnit.path} uses the planned /usr/bin/hgs executable`,
      })
    }
  }

  const systemUnit = facts.systemUnit ?? { exists: false, status: "missing" }
  if (systemUnit.exists) {
    findings.push({
      level: "info",
      code: "installed-system-unit",
      detail: `installed system user unit found at ${systemUnit.path}`,
    })

    if (userUnit.status === "missing") {
      if (systemUnit.status !== "readable") {
        add(
          "possible",
          "uninspectable-system-unit",
          `${systemUnit.path}: ${systemUnit.detail ?? "unit is unreadable"}`,
        )
      } else if (systemUnit.execStart.status !== "ok") {
        add(
          "possible",
          "malformed-system-unit",
          `${systemUnit.path}: ${systemUnit.execStart.detail}`,
        )
      } else if (systemUnit.execStart.executable !== "/usr/bin/hgs") {
        const confirmed =
          local.legacyGo && systemUnit.execStart.executable === local.path
        add(
          confirmed ? "confirmed" : "possible",
          "system-unit-collision",
          `${systemUnit.path} uses ExecStart=${systemUnit.execStart.value}`,
        )
      }
    }
  }

  if (facts.usrExecutable?.exists && facts.usrExecutable.legacyGo) {
    add(
      "confirmed",
      "legacy-usr-go-binary",
      `/usr/bin/hgs contains Go module ${facts.usrExecutable.module}`,
    )
  } else if (facts.usrExecutable?.exists) {
    findings.push({
      level: "info",
      code: "installed-usr-executable",
      detail: "/usr/bin/hgs already exists",
    })
  }

  const service = facts.service ?? {}
  if (service.activeState === "active" && severity !== "none") {
    findings.push({
      level: "info",
      code: "colliding-service-active",
      detail: "hgs.service is currently active",
    })
  } else if (service.activeState) {
    findings.push({
      level: "info",
      code: "service-state",
      detail: `hgs.service active state is ${service.activeState}`,
    })
  }

  if (service.unitFileState) {
    findings.push({
      level: "info",
      code: "service-enable-state",
      detail: `hgs.service unit-file state is ${service.unitFileState}`,
    })
  }

  return {
    classification: severity,
    findings,
  }
}

export function formatLegacyReport(report) {
  const title = {
    none: "No legacy HGS installation collision was detected.",
    possible: "A possible legacy HGS installation collision was detected.",
    confirmed: "A confirmed legacy HGS installation collision was detected.",
  }[report.classification]
  const lines = [title]

  for (const finding of report.findings) {
    lines.push(`[${finding.level.toUpperCase()}] ${finding.detail}`)
  }

  if (report.classification !== "none") {
    lines.push(
      "Review the reported executable and unit before installing the AGS rewrite.",
      "No files, processes, or services were changed.",
    )
  } else {
    lines.push("No files, processes, or services were changed.")
  }

  return lines.join("\n")
}
