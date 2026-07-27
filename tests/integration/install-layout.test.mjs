import assert from "node:assert/strict"
import { spawnSync } from "node:child_process"
import {
  existsSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  statSync,
} from "node:fs"
import { tmpdir } from "node:os"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

const projectRoot = dirname(dirname(dirname(fileURLToPath(import.meta.url))))

function runMake(target, installRoot) {
  return spawnSync("make", [target, `DESTDIR=${installRoot}`], {
    cwd: projectRoot,
    encoding: "utf8",
  })
}

test("stages and removes the runtime layout", () => {
  const installRoot = mkdtempSync(join(tmpdir(), "hgs-install-"))
  const executable = join(installRoot, "usr/bin/hgs")
  const service = join(installRoot, "usr/lib/systemd/user/hgs.service")
  const readme = join(installRoot, "usr/share/doc/hgs/README.md")

  try {
    const install = runMake("install", installRoot)
    assert.equal(install.status, 0, install.stderr || install.stdout)

    assert.equal(statSync(executable).mode & 0o777, 0o755)
    assert.equal(statSync(service).mode & 0o777, 0o644)
    assert.equal(statSync(readme).mode & 0o777, 0o644)

    const unit = readFileSync(service, "utf8")
    assert.match(unit, /^PartOf=graphical-session\.target$/m)
    assert.match(unit, /^Requires=graphical-session\.target$/m)
    assert.match(unit, /^ConditionEnvironment=WAYLAND_DISPLAY$/m)
    assert.match(unit, /^ExecStart=\/usr\/bin\/hgs$/m)
    assert.match(unit, /^Restart=on-failure$/m)

    const uninstall = runMake("uninstall", installRoot)
    assert.equal(uninstall.status, 0, uninstall.stderr || uninstall.stdout)
    assert.equal(existsSync(executable), false)
    assert.equal(existsSync(service), false)
    assert.equal(existsSync(readme), false)
  } finally {
    rmSync(installRoot, { recursive: true, force: true })
  }
})
