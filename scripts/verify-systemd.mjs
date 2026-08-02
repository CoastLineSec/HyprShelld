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
const executable = join(projectRoot, "build/hgs")
const sourceUnit = join(projectRoot, "distro/systemd/hgs.service")
const verifyRoot = mkdtempSync(join(tmpdir(), "hgs-systemd-verify-"))
const verifyUnit = join(verifyRoot, "hgs.service")

try {
  if (!existsSync(executable)) {
    throw new Error("build/hgs is missing; run npm run bundle first")
  }

  const unit = readFileSync(sourceUnit, "utf8")
  const runnableUnit = unit.replace(
    "ExecStart=/usr/bin/hgs",
    `ExecStart=${executable}`,
  )

  if (runnableUnit === unit) {
    throw new Error("hgs.service does not contain its expected ExecStart path")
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
