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
  const installRoot = mkdtempSync(join(tmpdir(), "hyprshelld-install-"))
  const module = join(installRoot, "usr/share/hyprshelld/hyprshelld.js")
  const executable = join(installRoot, "usr/bin/hyprshelld")
  const service = join(installRoot, "usr/lib/systemd/user/hyprshelld.service")
  const readme = join(installRoot, "usr/share/doc/hyprshelld/README.md")
  const settingsModule = join(installRoot, "usr/share/hyprshelld/hyprshelld-settings.js")
  const settings = join(installRoot, "usr/bin/hyprshelld-settings")
  const surfacesModule = join(installRoot, "usr/share/hyprshelld/hyprshelld-surfaces.js")
  const surfaces = join(installRoot, "usr/libexec/hyprshelld/hyprshelld-surfaces")
  const colorsModule = join(installRoot, "usr/share/hyprshelld/hyprshelld-colord.js")
  const colors = join(installRoot, "usr/libexec/hyprshelld/hyprshelld-colord")
  const themesModule = join(installRoot, "usr/share/hyprshelld/hyprshelld-themed.js")
  const themes = join(installRoot, "usr/libexec/hyprshelld/hyprshelld-themed")
  const colorsLicense = join(
    installRoot,
    "usr/share/licenses/hyprshelld/material-color-utilities.txt",
  )
  const desktopEntry = join(
    installRoot,
    "usr/share/applications/io.github.coastlinesec.hyprshelld.Settings.desktop",
  )

  try {
    const install = runMake("install", installRoot)
    assert.equal(install.status, 0, install.stderr || install.stdout)

    assert.equal(statSync(settingsModule).mode & 0o777, 0o644)
    assert.equal(statSync(settings).mode & 0o777, 0o755)
    assert.equal(statSync(surfacesModule).mode & 0o777, 0o644)
    assert.equal(statSync(surfaces).mode & 0o777, 0o755)
    assert.equal(statSync(colorsModule).mode & 0o777, 0o644)
    assert.equal(statSync(colors).mode & 0o777, 0o755)
    assert.equal(statSync(themesModule).mode & 0o777, 0o644)
    assert.equal(statSync(themes).mode & 0o777, 0o755)
    assert.equal(statSync(colorsLicense).mode & 0o777, 0o644)
    assert.equal(statSync(desktopEntry).mode & 0o777, 0o644)

    // Settings is a standalone application and has its own command. It must
    // remain launchable even when the HyprShelld service is unavailable.
    const entry = readFileSync(desktopEntry, "utf8")
    assert.match(entry, /^Exec=\/usr\/bin\/hyprshelld-settings$/m)
    assert.match(entry, /^StartupWMClass=io\.github\.coastlinesec\.hyprshelld\.Settings$/m)

    assert.equal(statSync(module).mode & 0o777, 0o644)
    assert.equal(statSync(executable).mode & 0o777, 0o755)
    assert.equal(statSync(service).mode & 0o777, 0o644)
    assert.equal(statSync(readme).mode & 0o777, 0o644)

    const unit = readFileSync(service, "utf8")
    assert.match(unit, /^PartOf=graphical-session\.target$/m)
    assert.match(unit, /^ConditionEnvironment=WAYLAND_DISPLAY$/m)
    assert.match(unit, /^ExecStart=\/usr\/bin\/hyprshelld$/m)
    assert.match(unit, /^ExecReload=\/usr\/bin\/hyprshelld reload$/m)
    assert.match(unit, /^Restart=on-failure$/m)

    const uninstall = runMake("uninstall", installRoot)
    assert.equal(uninstall.status, 0, uninstall.stderr || uninstall.stdout)
    assert.equal(existsSync(settingsModule), false)
    assert.equal(existsSync(settings), false)
    assert.equal(existsSync(surfacesModule), false)
    assert.equal(existsSync(surfaces), false)
    assert.equal(existsSync(colorsModule), false)
    assert.equal(existsSync(colors), false)
    assert.equal(existsSync(themesModule), false)
    assert.equal(existsSync(themes), false)
    assert.equal(existsSync(colorsLicense), false)
    assert.equal(existsSync(desktopEntry), false)
    assert.equal(existsSync(module), false)
    assert.equal(existsSync(executable), false)
    assert.equal(existsSync(service), false)
    assert.equal(existsSync(readme), false)
  } finally {
    rmSync(installRoot, { recursive: true, force: true })
  }
})

test("the installed launcher runs the installed module", () => {
  const installRoot = mkdtempSync(join(tmpdir(), "hyprshelld-install-"))
  const executable = join(installRoot, "usr/bin/hyprshelld")

  try {
    const install = runMake("install", installRoot)
    assert.equal(install.status, 0, install.stderr || install.stdout)

    const launcher = readFileSync(executable, "utf8")

    // The launcher must not carry its own payload. A bundle that decodes
    // itself at runtime costs a megabyte on every invocation and names its
    // scratch file from the first bytes of that payload, so two unrelated
    // executables silently share one file.
    assert.ok(
      launcher.length < 1024,
      `launcher should be a small script, got ${launcher.length} bytes`,
    )
    assert.doesNotMatch(launcher, /base64/)
    assert.doesNotMatch(launcher, /-ags\.js/)

    assert.match(launcher, /^#!\/usr\/bin\/bash$/m)
    assert.match(launcher, /module="\/usr\/share\/hyprshelld\/hyprshelld\.js"/)
    assert.match(launcher, /^exec env LD_PRELOAD=.* -m "\$module" "\$@"$/m)

    const syntax = spawnSync("bash", ["-n", executable], { encoding: "utf8" })
    assert.equal(syntax.status, 0, syntax.stderr)
  } finally {
    rmSync(installRoot, { recursive: true, force: true })
  }
})
