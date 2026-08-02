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
 * morph regression that reproduced on every commit, including the baseline.
 *
 * `npm run verify:runtime*` bundles first. This catches the case where the
 * harness is run directly.
 */

const BUNDLES = ["hgs.js", "hgs-surfaces.js", "hgs-settings.js"]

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
  const sourceTime = newestModification(join(projectRoot, "src"))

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
    if (bundleTime < sourceTime) {
      throw new Error(
        `${bundle} is older than src/. The harness runs build/, not src/, so this would ` +
          "verify code that is not in the working tree. Run `npm run bundle` first.",
      )
    }
  }
}
