import { spawnSync } from "node:child_process"
import {
  accessSync,
  constants,
  existsSync,
  readFileSync,
  statSync,
} from "node:fs"
import { homedir } from "node:os"
import { join } from "node:path"

import {
  LEGACY_GO_MODULE,
  classifyLegacyInstallation,
  formatLegacyReport,
  parseUnitExecStart,
  resolveExecutableFromPath,
} from "./lib/legacy-installation.mjs"

function isExecutable(path) {
  try {
    accessSync(path, constants.X_OK)
    return statSync(path).isFile()
  } catch {
    return false
  }
}

function inspectExecutable(path) {
  if (!existsSync(path)) {
    return { exists: false, path }
  }

  const result = spawnSync("go", ["version", "-m", path], {
    encoding: "utf8",
  })
  if (result.error || result.status !== 0) {
    return {
      exists: true,
      path,
      legacyGo: false,
      detail: result.error?.message ?? (result.stderr.trim() || "Go metadata unavailable"),
    }
  }

  const moduleLine = result.stdout
    .split(/\r?\n/)
    .map((line) => line.trim())
    .find((line) => line.startsWith("path\t"))
  const module = moduleLine?.slice("path\t".length) ?? null
  return {
    exists: true,
    path,
    legacyGo: module === LEGACY_GO_MODULE,
    module,
  }
}

function inspectUserUnit(path) {
  if (!existsSync(path)) {
    return { exists: false, status: "missing", path }
  }

  try {
    const content = readFileSync(path, "utf8")
    return {
      exists: true,
      status: "readable",
      path,
      execStart: parseUnitExecStart(content),
    }
  } catch (/** @type {any} */ error) {
    return { exists: true, status: "unreadable", path, detail: error.message }
  }
}

function inspectService() {
  const result = spawnSync(
    "systemctl",
    [
      "--user",
      "show",
      "hgs.service",
      "--property=LoadState",
      "--property=ActiveState",
      "--property=UnitFileState",
      "--property=FragmentPath",
      "--no-pager",
    ],
    { encoding: "utf8" },
  )

  if (result.error || result.status !== 0) {
    return {
      queryAvailable: false,
      detail: result.error?.message ?? (result.stderr.trim() || "systemctl query failed"),
    }
  }

  const properties = Object.fromEntries(
    result.stdout
      .split(/\r?\n/)
      .filter(Boolean)
      .map((line) => {
        const separator = line.indexOf("=")
        return separator < 0
          ? [line, ""]
          : [line.slice(0, separator), line.slice(separator + 1)]
      }),
  )

  return {
    queryAvailable: true,
    loadState: properties.LoadState,
    activeState: properties.ActiveState,
    unitFileState: properties.UnitFileState,
    fragmentPath: properties.FragmentPath,
  }
}

function inspectSystemUnit() {
  for (const path of [
    "/etc/systemd/user/hgs.service",
    "/usr/local/lib/systemd/user/hgs.service",
    "/usr/lib/systemd/user/hgs.service",
  ]) {
    if (existsSync(path)) {
      return inspectUserUnit(path)
    }
  }
  return { exists: false, status: "missing" }
}

try {
  const localPath = "/usr/local/bin/hgs"
  const userUnitPath = join(homedir(), ".config/systemd/user/hgs.service")
  const facts = {
    pathExecutable: resolveExecutableFromPath(process.env.PATH, isExecutable),
    localExecutable: inspectExecutable(localPath),
    usrExecutable: inspectExecutable("/usr/bin/hgs"),
    userUnit: inspectUserUnit(userUnitPath),
    systemUnit: inspectSystemUnit(),
    service: inspectService(),
  }
  const report = classifyLegacyInstallation(facts)
  console.log(formatLegacyReport(report))
  const exitCodes = { none: 0, possible: 1, confirmed: 2 }
  // An unknown classification must fail loud, not exit 0 via undefined.
  process.exitCode = exitCodes[report.classification] ?? 2
} catch (/** @type {any} */ error) {
  console.error(`Legacy installation preflight could not complete: ${error.message}`)
  process.exitCode = 1
}
