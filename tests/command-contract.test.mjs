import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))
const manifest = JSON.parse(readFileSync(join(projectRoot, "package.json"), "utf8"))
const tsconfig = JSON.parse(readFileSync(join(projectRoot, "tsconfig.json"), "utf8"))

test("exposes the development command hierarchy", () => {
  for (const name of [
    "bootstrap",
    "bundle",
    "check",
    "check:fast",
    "preflight:legacy",
    "test",
    "typecheck",
    "verify:environment",
    "verify:install",
    "verify:runtime",
    "verify:runtime:glass",
    "verify:runtime:storm",
    "verify:runtime:storm:glass",
    "verify:systemd",
  ]) {
    assert.equal(typeof manifest.scripts[name], "string", `${name} is missing`)
  }
  // Retired: `types` was a pure alias of bootstrap and `syntaxcheck` a
  // no-check tsc run; a command that exists must mean something.
  assert.equal(manifest.scripts.types, undefined)
  assert.equal(manifest.scripts.syntaxcheck, undefined)
})

test("collects finite command output before reporting process completion", () => {
  const source = readFileSync(
    join(projectRoot, "src", "services", "process", "AgsCommandRunner.ts"),
    "utf8",
  )
  assert.match(source, /communicate_utf8_async/)
  assert.match(source, /communicate_utf8_finish/)
  assert.doesNotMatch(source, /from "ags\/process"/)
  assert.doesNotMatch(source, /\bsh\b|shell_parse_argv/)
})

test("runs complete verification stages in the intended order", () => {
  const complete = manifest.scripts.check
  const stages = [
    "verify:environment",
    "typecheck",
    "test",
    "bundle",
    "verify:systemd",
    "verify:install",
  ]
  let previous = -1
  for (const stage of stages) {
    const index = complete.indexOf(`npm run ${stage}`)
    assert.ok(index > previous, `${stage} is absent or out of order`)
    previous = index
  }
  assert.doesNotMatch(complete, /preflight:legacy/)
})

test("typechecks every first-party TypeScript and TSX source", () => {
  assert.equal(tsconfig.compilerOptions.strict, true)
  assert.equal(tsconfig.compilerOptions.noEmit, true)
  assert.deepEqual(
    tsconfig.include.filter((path) => path.startsWith("src/")),
    ["src/**/*.ts", "src/**/*.tsx"],
  )
  assert.doesNotMatch(manifest.scripts.typecheck, /--noCheck/)
  assert.match(tsconfig.compilerOptions.paths["ags/*"][0], /^\.\/\.generated\/types/)
})
