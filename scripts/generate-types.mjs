import { spawnSync } from "node:child_process"
import { readFileSync, writeFileSync } from "node:fs"
import { dirname, join } from "node:path"
import { fileURLToPath } from "node:url"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))
const generators = [
  ["ags", ["types", "Astal-4.0", "--update", "--directory", "."]],
  ["ags", ["types", "GLibUnix-2.0", "--update", "--directory", "."]],
  [
    join(projectRoot, "node_modules/.bin/ts-for-gir"),
    [
      "generate",
      "Adw-1",
      "--ignoreVersionConflicts",
      "--outdir",
      "@girs",
    ],
  ],
]

for (const [command, args] of generators) {
  const result = spawnSync(command, args, {
    cwd: projectRoot,
    stdio: "inherit",
  })

  if (result.error) {
    throw result.error
  }
  if (result.status !== 0) {
    process.exit(result.status ?? 1)
  }
}

const tsconfigPath = join(projectRoot, "tsconfig.json")
const tsconfig = readFileSync(tsconfigPath, "utf8")
if (!tsconfig.endsWith("\n")) {
  writeFileSync(tsconfigPath, `${tsconfig}\n`)
}
