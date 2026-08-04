import { spawnSync } from "node:child_process"
import {
  existsSync,
  lstatSync,
  readFileSync,
  realpathSync,
} from "node:fs"
import { dirname, join, resolve } from "node:path"
import { fileURLToPath } from "node:url"

import {
  DEVELOPMENT_BASELINE,
  GENERATED_DECLARATIONS,
  evaluateEnvironment,
  formatEnvironmentReport,
} from "./lib/development-environment.mjs"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))
const agsRoot = resolve(
  process.env.HYPRSHELLD_AGS_JS_ROOT ?? DEVELOPMENT_BASELINE.ags.systemRoot,
)

function run(command, args) {
  const result = spawnSync(command, args, { encoding: "utf8" })
  if (result.error) {
    return {
      available: false,
      detail: /** @type {NodeJS.ErrnoException} */ (result.error).code === "ENOENT"
        ? "not found in PATH"
        : result.error.message,
    }
  }
  if (result.status !== 0) {
    return {
      available: false,
      detail: (result.stderr || result.stdout || `exit ${result.status}`).trim(),
    }
  }
  return {
    available: true,
    version: result.stdout.trim(),
    detail: result.stdout.trim() || "available",
  }
}

function packageMetadata(path) {
  try {
    const parsed = JSON.parse(readFileSync(path, "utf8"))
    if (typeof parsed.version !== "string") {
      throw new Error("version is missing")
    }
    return { available: true, path, version: parsed.version }
  } catch (/** @type {any} */ error) {
    return { available: false, path, detail: error.message }
  }
}

function generatedLink(path, expectedTarget) {
  try {
    const stat = lstatSync(path)
    if (!stat.isSymbolicLink()) {
      return { status: "wrong-type", detail: `${path} is not a symbolic link` }
    }
    const actualTarget = realpathSync(path)
    const expected = realpathSync(expectedTarget)
    if (actualTarget !== expected) {
      return {
        status: "stale",
        detail: `${path} resolves to ${actualTarget}; expected ${expected}`,
      }
    }
    return { status: "ok", detail: `${path} -> ${actualTarget}` }
  } catch (/** @type {any} */ error) {
    return {
      status: error.code === "ENOENT" ? "missing" : "broken",
      detail: `${path}: ${error.message}`,
    }
  }
}

function girNamespace(namespace, version) {
  const result = run("g-ir-inspect", [
    namespace,
    `--version=${version}`,
    "--print-typelibs",
  ])
  return {
    available: result.available,
    detail: result.available ? `${namespace}-${version}` : result.detail,
  }
}

function projectNpmPackages() {
  const manifest = JSON.parse(readFileSync(join(projectRoot, "package.json"), "utf8"))
  const missing = []
  const mismatched = []

  for (const [name, expectedVersion] of Object.entries(manifest.devDependencies ?? {})) {
    const metadataPath = join(projectRoot, "node_modules", name, "package.json")
    const metadata = packageMetadata(metadataPath)
    if (!metadata.available) {
      missing.push(`${name}@${expectedVersion} is not installed`)
    } else if (metadata.version !== expectedVersion) {
      mismatched.push(`${name} is ${metadata.version}; expected ${expectedVersion}`)
    }
  }

  return { missing, mismatched }
}

function generatedState(agsMetadata, gnimMetadata) {
  const missing = GENERATED_DECLARATIONS.filter(
    (path) => !existsSync(join(projectRoot, path)),
  )
  const stale = []

  if (!missing.includes(".generated/types/manifest.json")) {
    try {
      const manifest = JSON.parse(
        readFileSync(join(projectRoot, ".generated/types/manifest.json"), "utf8"),
      )
      if (manifest.schemaVersion !== 1) {
        stale.push(`declaration manifest schema is ${manifest.schemaVersion ?? "missing"}`)
      }
      if (manifest.agsVersion !== agsMetadata.version) {
        stale.push(`declarations target AGS ${manifest.agsVersion ?? "unknown"}`)
      }
      if (manifest.gnimVersion !== gnimMetadata.version) {
        stale.push(`declarations target Gnim ${manifest.gnimVersion ?? "unknown"}`)
      }
      if (manifest.agsRoot !== realpathSync(agsRoot)) {
        stale.push(`declarations target AGS root ${manifest.agsRoot ?? "unknown"}`)
      }
    } catch (/** @type {any} */ error) {
      stale.push(`declaration manifest is unreadable: ${error.message}`)
    }
  }

  return { missing, stale }
}

function collectFacts() {
  const commands = {
    node: run(process.execPath, ["--version"]),
    npm: run("npm", ["--version"]),
    ags: run("ags", ["--version"]),
    gjs: run("gjs", ["--version"]),
  }
  const native = {
    gtk4: run("pkg-config", ["--modversion", "gtk4"]),
    gtk4LayerShell: run("pkg-config", ["--modversion", "gtk4-layer-shell-0"]),
    libadwaita: run("pkg-config", ["--modversion", "libadwaita-1"]),
  }
  const gnimRoot = join(agsRoot, "node_modules/gnim")
  const agsMetadata = packageMetadata(join(agsRoot, "package.json"))
  const gnimMetadata = packageMetadata(join(gnimRoot, "package.json"))

  return {
    commands,
    native,
    metadata: {
      ags: agsMetadata,
      gnim: gnimMetadata,
    },
    links: {
      ags: generatedLink(join(projectRoot, "node_modules/ags"), agsRoot),
      gnim: generatedLink(join(projectRoot, "node_modules/gnim"), gnimRoot),
    },
    girNamespaces: {
      "Astal-4.0": girNamespace("Astal", "4.0"),
      "GLibUnix-2.0": girNamespace("GLibUnix", "2.0"),
      "GioUnix-2.0": girNamespace("GioUnix", "2.0"),
    },
    npmPackages: projectNpmPackages(),
    generated: generatedState(agsMetadata, gnimMetadata),
  }
}

try {
  const report = evaluateEnvironment(collectFacts())
  console.log(formatEnvironmentReport(report))
  process.exitCode = report.ok ? 0 : 1
} catch (/** @type {any} */ error) {
  console.error(`Environment verification could not complete: ${error.message}`)
  process.exitCode = 1
}
