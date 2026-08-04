import { spawnSync } from "node:child_process"
import {
  existsSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs"
import { tmpdir } from "node:os"
import { dirname, join } from "node:path"
import { fileURLToPath } from "node:url"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))
const executable = join(projectRoot, "build/hyprshelld")
const sourceUnit = join(projectRoot, "distro/systemd/hyprshelld.service")
const verifyRoot = mkdtempSync(join(tmpdir(), "hyprshelld-systemd-verify-"))
const verifyUnit = join(verifyRoot, "hyprshelld.service")

try {
  if (!existsSync(executable)) {
    throw new Error("build/hyprshelld is missing; run npm run bundle first")
  }

  const unit = readFileSync(sourceUnit, "utf8")
  const runnableUnit = unit
    .replace(
      "ExecStart=/usr/bin/hyprshelld",
      `ExecStart=${executable}`,
    )
    .replace(
      "ExecReload=/usr/bin/hyprshelld reload",
      `ExecReload=${executable} reload`,
    )

  if (
    runnableUnit === unit ||
    runnableUnit.includes("/usr/bin/hyprshelld")
  ) {
    throw new Error(
      "hyprshelld.service does not contain its expected start and reload paths",
    )
  }

  writeFileSync(verifyUnit, runnableUnit)

  const result = spawnSync(
    "systemd-analyze",
    ["--user", "verify", verifyUnit],
    { stdio: "inherit" },
  )

  if (result.error) {
    throw result.error
  }
  if (result.status !== 0) {
    process.exitCode = result.status ?? 1
  }
} catch (/** @type {any} */ error) {
  console.error(`systemd verification failed: ${error.message}`)
  process.exitCode = 1
} finally {
  rmSync(verifyRoot, { recursive: true, force: true })
}
