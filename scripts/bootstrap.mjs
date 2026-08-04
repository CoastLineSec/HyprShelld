import { spawnSync } from "node:child_process"
import {
  existsSync,
  lstatSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  realpathSync,
  renameSync,
  rmSync,
  symlinkSync,
  unlinkSync,
  writeFileSync,
} from "node:fs"
import { dirname, join, resolve } from "node:path"
import { fileURLToPath } from "node:url"

import { DEVELOPMENT_BASELINE } from "./lib/development-environment.mjs"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))
const agsRoot = resolve(
  process.env.HYPRSHELLD_AGS_JS_ROOT ?? DEVELOPMENT_BASELINE.ags.systemRoot,
)
const gnimRoot = join(agsRoot, "node_modules/gnim")
const typescript = join(projectRoot, "node_modules/.bin/tsc")

function readPackage(path, label) {
  try {
    const metadata = JSON.parse(readFileSync(path, "utf8"))
    if (typeof metadata.version !== "string") {
      throw new Error("version is missing")
    }
    return metadata
  } catch (/** @type {any} */ error) {
    throw new Error(`${label} package metadata is unavailable at ${path}: ${error.message}`)
  }
}

function run(command, args, label) {
  const result = spawnSync(command, args, {
    cwd: projectRoot,
    stdio: "inherit",
  })

  if (result.error) {
    throw new Error(`${label} could not start: ${result.error.message}`)
  }
  if (result.status !== 0) {
    throw new Error(`${label} failed with exit status ${result.status ?? 1}`)
  }
}

function collectTypeScriptFiles(root) {
  const files = []

  function visit(directory) {
    for (const entry of readdirSync(directory, { withFileTypes: true })) {
      const path = join(directory, entry.name)
      if (entry.isDirectory()) {
        visit(path)
      } else if (entry.isFile() && entry.name.endsWith(".ts")) {
        files.push(path)
      }
    }
  }

  visit(root)
  return files.sort()
}

function ensureGeneratedLink(path, target) {
  const resolvedTarget = realpathSync(target)

  try {
    const stat = lstatSync(path)
    if (!stat.isSymbolicLink()) {
      throw new Error(
        `${path} already exists and is not a generated symbolic link; move it aside manually`,
      )
    }

    try {
      if (realpathSync(path) === resolvedTarget) {
        console.log(`Kept ${path} -> ${resolvedTarget}`)
        return
      }
    } catch {
      // A broken generated link is safe to replace.
    }
    unlinkSync(path)
  } catch (/** @type {any} */ error) {
    if (error.code !== "ENOENT") {
      throw error
    }
  }

  symlinkSync(resolvedTarget, path, "dir")
  console.log(`Linked ${path} -> ${resolvedTarget}`)
}

function emitDeclarations(sourceRoot, destination, label) {
  const sourceFiles = collectTypeScriptFiles(sourceRoot)
  if (sourceFiles.length === 0) {
    throw new Error(`${label} has no TypeScript sources at ${sourceRoot}`)
  }

  run(
    typescript,
    [
      "--declaration",
      "--emitDeclarationOnly",
      "--noCheck",
      "--module",
      "ES2022",
      "--moduleResolution",
      "Bundler",
      "--target",
      "ES2020",
      "--skipLibCheck",
      "--rootDir",
      sourceRoot,
      "--outDir",
      destination,
      ...sourceFiles,
    ],
    `${label} declaration generation`,
  )
}

function replaceGeneratedDirectory(source, destination) {
  const backup = `${destination}.previous-${process.pid}`
  mkdirSync(dirname(destination), { recursive: true })

  if (existsSync(backup)) {
    rmSync(backup, { recursive: true, force: true })
  }
  if (existsSync(destination)) {
    renameSync(destination, backup)
  }

  try {
    renameSync(source, destination)
    rmSync(backup, { recursive: true, force: true })
  } catch (/** @type {any} */ error) {
    if (existsSync(backup) && !existsSync(destination)) {
      renameSync(backup, destination)
    }
    throw error
  }
}

function assertGenerated(path) {
  if (!existsSync(path)) {
    throw new Error(`bootstrap did not generate ${path}`)
  }
}

let temporaryRoot = null

try {
  const agsMetadata = readPackage(join(agsRoot, "package.json"), "AGS")
  const gnimMetadata = readPackage(join(gnimRoot, "package.json"), "Gnim")
  const agsMajor = Number(agsMetadata.version.split(".")[0])
  if (agsMajor !== DEVELOPMENT_BASELINE.ags.major) {
    throw new Error(
      `AGS ${agsMetadata.version} is unsupported; expected major ${DEVELOPMENT_BASELINE.ags.major}`,
    )
  }
  const [gnimMajor, gnimMinor, gnimPatch] = gnimMetadata.version
    .split(".")
    .map(Number)
  const gnimSupported =
    gnimMajor === DEVELOPMENT_BASELINE.gnim.major &&
    (gnimMinor > DEVELOPMENT_BASELINE.gnim.minimumMinor ||
      (gnimMinor === DEVELOPMENT_BASELINE.gnim.minimumMinor &&
        gnimPatch >= DEVELOPMENT_BASELINE.gnim.minimumPatch))
  if (!gnimSupported) {
    const minimum = [
      DEVELOPMENT_BASELINE.gnim.major,
      DEVELOPMENT_BASELINE.gnim.minimumMinor,
      DEVELOPMENT_BASELINE.gnim.minimumPatch,
    ].join(".")
    throw new Error(
      `Gnim ${gnimMetadata.version} is unsupported; expected >=${minimum} and <2`,
    )
  }

  readPackage(join(projectRoot, "node_modules/typescript/package.json"), "TypeScript")
  readPackage(
    join(projectRoot, "node_modules/@ts-for-gir/cli/package.json"),
    "@ts-for-gir/cli",
  )

  mkdirSync(join(projectRoot, "node_modules"), { recursive: true })
  ensureGeneratedLink(join(projectRoot, "node_modules/ags"), agsRoot)
  ensureGeneratedLink(join(projectRoot, "node_modules/gnim"), gnimRoot)

  mkdirSync(join(projectRoot, "build"), { recursive: true })
  temporaryRoot = mkdtempSync(join(projectRoot, "build/bootstrap-"))
  const girRoot = join(temporaryRoot, "gir")
  const declarationRoot = join(temporaryRoot, "types")

  run(
    "ags",
    ["types", "Astal-4.0", "--directory", girRoot],
    "Astal GIR declaration generation",
  )
  run(
    "ags",
    ["types", "GLibUnix-2.0", "--directory", girRoot],
    "GLibUnix GIR declaration generation",
  )
  run(
    "ags",
    ["types", "GioUnix-2.0", "--directory", girRoot],
    "GioUnix GIR declaration generation",
  )
  run(
    "ags",
    ["types", "Adw-1", "--directory", girRoot],
    "Adw GIR declaration generation",
  )
  run(
    "ags",
    ["types", "Gtk4LayerShell-1.0", "--directory", girRoot],
    "Gtk4LayerShell GIR declaration generation",
  )
  emitDeclarations(join(agsRoot, "lib"), join(declarationRoot, "ags"), "AGS")
  emitDeclarations(join(gnimRoot, "dist"), join(declarationRoot, "gnim"), "Gnim")
  writeFileSync(
    join(declarationRoot, "manifest.json"),
    `${JSON.stringify(
      {
        schemaVersion: 1,
        agsRoot: realpathSync(agsRoot),
        agsVersion: agsMetadata.version,
        gnimVersion: gnimMetadata.version,
      },
      null,
      2,
    )}\n`,
  )

  assertGenerated(join(girRoot, "@girs/astal-4.0.d.ts"))
  assertGenerated(join(girRoot, "@girs/glibunix-2.0.d.ts"))
  assertGenerated(join(girRoot, "@girs/gtk4layershell-1.0.d.ts"))
  assertGenerated(join(declarationRoot, "ags/gtk4/jsx-runtime.d.ts"))
  assertGenerated(join(declarationRoot, "gnim/gtk4/jsx-runtime.d.ts"))
  assertGenerated(join(declarationRoot, "manifest.json"))

  replaceGeneratedDirectory(join(girRoot, "@girs"), join(projectRoot, "@girs"))
  replaceGeneratedDirectory(declarationRoot, join(projectRoot, ".generated/types"))

  console.log(
    `Generated local declarations for AGS ${agsMetadata.version} and Gnim ${gnimMetadata.version}.`,
  )
} catch (/** @type {any} */ error) {
  console.error(`Bootstrap failed: ${error.message}`)
  process.exitCode = 1
} finally {
  if (temporaryRoot) {
    rmSync(temporaryRoot, { recursive: true, force: true })
  }
}
