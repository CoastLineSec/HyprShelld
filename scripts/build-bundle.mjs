#!/usr/bin/env node

// Builds an executable from a source entry point.
//
// `ags bundle` emits a single bash script that carries its JavaScript as a
// base64 blob and decodes it to $XDG_RUNTIME_DIR on every invocation. That
// costs a megabyte of decoding before even `hyprshelld ping` can answer, and the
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

// A decoded module smaller than this cannot be a real bundle. The smallest
// artifact this repository produces is the ~350 KB supervisor; anything below
// the floor means the payload was misread, not that the program shrank.
const MINIMUM_MODULE_BYTES = 65_536

/** @returns {never} */
function fail(message) {
  // Thrown, not exited: the wrapper cleanup in build()'s finally must run on
  // every failure path, and process.exit would skip it.
  throw new Error(message)
}

// Reads the wrapper by its structure rather than by fixed line numbers: the
// payload is whatever sits inside the heredoc, the launch line is the
// LD_PRELOAD line after it. A layout change in `ags bundle` then fails loudly
// here instead of producing a silently corrupt module.
function extractWrapper(lines) {
  const openIndex = lines.findIndex((line) => /<<\s*'?\w+'?/.test(line))
  if (openIndex === -1) {
    fail("ags bundle wrapper has no heredoc payload")
  }
  const open = /<<\s*'?(\w+)'?/.exec(lines[openIndex])
  if (!open) {
    fail("ags bundle wrapper heredoc marker could not be parsed")
  }
  const delimiter = open[1]
  const closeIndex = lines.indexOf(delimiter, openIndex + 1)
  if (closeIndex === -1) {
    fail(`ags bundle wrapper heredoc is not terminated by ${delimiter}`)
  }
  const payload = lines.slice(openIndex + 1, closeIndex).join("")
  const launch = lines
    .slice(closeIndex + 1)
    .find((line) => line.startsWith("LD_PRELOAD="))
  if (!launch) {
    fail("ags bundle wrapper has no LD_PRELOAD launch line after the payload")
  }
  return { payload, launch }
}

function decodePayload(payload) {
  if (!/^[A-Za-z0-9+/]+=*$/.test(payload)) {
    fail("ags bundle payload is not base64")
  }
  const module = Buffer.from(payload, "base64")
  if (module.length < MINIMUM_MODULE_BYTES) {
    fail(
      `decoded module is ${module.length} bytes; a real bundle is far larger, ` +
        "so the wrapper payload was misread",
    )
  }
  return module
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
export HYPRSHELLD_RUNTIME_DIR="$here"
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

    const { payload, launch } = extractWrapper(
      readFileSync(wrapperPath, "utf8").split("\n"),
    )
    const moduleName = `${name}.js`
    const modulePath = join(BUILD_DIR, moduleName)
    writeFileSync(modulePath, decodePayload(payload))

    const executablePath = join(BUILD_DIR, name)
    writeFileSync(
      executablePath,
      launcher({ ...parseLaunchLine(launch), moduleName, installedModule }),
    )
    chmodSync(executablePath, 0o755)
    process.stdout.write(
      `build-bundle: ${name} -> build/${name}, build/${moduleName}\n`,
    )
  } finally {
    rmSync(wrapperPath, { force: true })
  }
}

const [entry, name, installedModule] = process.argv.slice(2)
try {
  if (!entry || !name || !installedModule) {
    fail("usage: build-bundle.mjs <entry> <name> <installed-module-path>")
  }
  build(entry, name, installedModule)
} catch (/** @type {any} */ error) {
  process.stderr.write(`build-bundle: ${error.message}\n`)
  process.exit(1)
}
