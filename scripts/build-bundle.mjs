#!/usr/bin/env node

// Builds an executable from a source entry point.
//
// `ags bundle` emits a single bash script that carries its JavaScript as a
// base64 blob and decodes it to $XDG_RUNTIME_DIR on every invocation. That
// costs a megabyte of decoding before even `hgs ping` can answer, and the
// runtime filename it picks is the first four bytes of the payload rather than
// a hash, so two unrelated bundles silently share one file.
//
// This unpacks the blob once at build time instead: the module is written next
// to a small launcher that runs it directly. The launcher inherits the
// interpreter and preload paths `ags` discovered, so it stays correct if those
// move.

import { execFileSync } from "node:child_process"
import { chmodSync, mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs"
import { dirname, join, resolve } from "node:path"
import { fileURLToPath } from "node:url"

const PROJECT_ROOT = resolve(dirname(fileURLToPath(import.meta.url)), "..")
const BUILD_DIR = join(PROJECT_ROOT, "build")

// The wrapper `ags bundle` writes: shebang, runtime path, blank, heredoc open,
// payload, heredoc close, blank, launch line.
const PAYLOAD_LINE = 4
const LAUNCH_LINE = 7

function fail(message) {
  process.stderr.write(`build-bundle: ${message}\n`)
  process.exit(1)
}

function parseLaunchLine(line) {
  // LD_PRELOAD="/path/to/libgtk4-layer-shell.so" /usr/bin/gjs -m $file $@
  const preload = /^LD_PRELOAD="([^"]*)"\s+(\S+)\s+-m\s/.exec(line)
  if (!preload) {
    fail(`could not read the launch line emitted by ags bundle: ${line}`)
  }
  return { preload: preload[1], interpreter: preload[2] }
}

function launcher({ preload, interpreter, moduleName, installedModule }) {
  // Resolves the module beside the launcher when running from the repository,
  // and falls back to the installed location. One artifact works in both, so
  // what ships is what was tested.
  return `#!/usr/bin/bash
self="$(readlink -f "\${BASH_SOURCE[0]}")"
here="$(dirname "$self")"
if [ -f "$here/${moduleName}" ]; then
  module="$here/${moduleName}"
else
  module="${installedModule}"
fi
export HGS_RUNTIME_DIR="$here"
exec env LD_PRELOAD="${preload}" ${interpreter} -m "$module" "$@"
`
}

function build(entry, name, installedModule) {
  mkdirSync(BUILD_DIR, { recursive: true })

  const wrapperPath = join(BUILD_DIR, `.${name}.ags-wrapper`)
  try {
    execFileSync(
      "ags",
      ["bundle", entry, wrapperPath, "--root", ".", "--gtk", "4"],
      { cwd: PROJECT_ROOT, stdio: ["ignore", "inherit", "inherit"] },
    )
  } catch (error) {
    fail(`ags bundle failed for ${entry}: ${error.message}`)
  }

  const lines = readFileSync(wrapperPath, "utf8").split("\n")
  const payload = lines[PAYLOAD_LINE]
  const launch = lines[LAUNCH_LINE]
  if (!payload || !launch) {
    fail("ags bundle produced an unexpected wrapper layout")
  }

  const moduleName = `${name}.js`
  const modulePath = join(BUILD_DIR, moduleName)
  writeFileSync(modulePath, Buffer.from(payload, "base64"))

  const executablePath = join(BUILD_DIR, name)
  writeFileSync(
    executablePath,
    launcher({ ...parseLaunchLine(launch), moduleName, installedModule }),
  )
  chmodSync(executablePath, 0o755)

  rmSync(wrapperPath)
  process.stdout.write(`build-bundle: ${name} -> build/${name}, build/${moduleName}\n`)
}

const [entry, name, installedModule] = process.argv.slice(2)
if (!entry || !name || !installedModule) {
  fail("usage: build-bundle.mjs <entry> <name> <installed-module-path>")
}
build(entry, name, installedModule)
