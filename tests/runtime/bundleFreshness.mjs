import { readdirSync, statSync } from "node:fs"
import { join } from "node:path"

/**
 * Refuses to run a nested-runtime verification against a stale bundle.
 *
 * The runtime harnesses execute `build/`, not `src/`. Nothing in the harness
 * itself reads the sources, so a bundle built before the change under test
 * passes or fails for reasons that have nothing to do with the working tree —
 * and the result looks authoritative either way. That cost a long debugging
 * session: a stale surfaces bundle turned an unrelated commit into a phantom
 * geometry regression that reproduced on every commit, including the baseline.
 *
 * `npm run verify:runtime*` bundles first. This catches the case where the
 * harness is run directly.
 */

const BUNDLES = [
  "hyprshelld.js",
  "hyprshelld-surfaces.js",
  "hyprshelld-colord.js",
  "hyprshelld-themed.js",
  "hyprshelld-settings.js",
]

// The bundler and the script wiring shape the bundle as much as src/ does; a
// bundle older than either would verify a build the current pipeline cannot
// produce.
const EXTRA_INPUTS = ["scripts/build-bundle.mjs", "package.json"]

function newestModification(directory) {
  let newest = 0
  for (const entry of readdirSync(directory, { withFileTypes: true })) {
    if (entry.name === "node_modules" || entry.name.startsWith(".")) continue
    const path = join(directory, entry.name)
    const time = entry.isDirectory()
      ? newestModification(path)
      : statSync(path).mtimeMs
    if (time > newest) newest = time
  }
  return newest
}

export function assertBundleIsFresh(projectRoot) {
  let sourceTime = newestModification(join(projectRoot, "src"))
  for (const input of EXTRA_INPUTS) {
    sourceTime = Math.max(sourceTime, statSync(join(projectRoot, input)).mtimeMs)
  }

  for (const bundle of BUNDLES) {
    const path = join(projectRoot, "build", bundle)
    let bundleTime
    try {
      bundleTime = statSync(path).mtimeMs
    } catch {
      throw new Error(
        `${bundle} has not been built. Run \`npm run bundle\` before a runtime verification.`,
      )
    }
    // Equal timestamps are ambiguous at millisecond resolution; a bundle that
    // cannot be proven newer than its inputs is treated as stale.
    if (bundleTime <= sourceTime) {
      throw new Error(
        `${bundle} is not newer than the sources. The harness runs build/, not src/, so ` +
          "this would verify code that is not in the working tree. Run `npm run bundle` first.",
      )
    }
  }
}
