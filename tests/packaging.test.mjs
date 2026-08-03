import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))

function read(...parts) {
  return readFileSync(join(projectRoot, ...parts), "utf8")
}

test("the desktop entry matches the Settings application identity", () => {
  const desktop = read(
    "distro",
    "applications",
    "io.github.coastlinesec.hgs.Settings.desktop",
  )
  const source = read("src", "settings", "SettingsApplication.ts")
  const declared = source.match(/SETTINGS_APPLICATION_ID = "([^"]+)"/)?.[1]
  assert.ok(declared, "SETTINGS_APPLICATION_ID must be declared")
  assert.match(desktop, new RegExp(`StartupWMClass=${declared}`))
  // The launcher starts Settings directly: routing through `hgs` printed
  // JSON to the launcher's stdout and would need no shell only by accident.
  assert.match(desktop, /Exec=\/usr\/bin\/hgs-settings/)

  const launcher = read("src", "settings", "launch.ts")
  assert.match(launcher, /INSTALLED_SETTINGS_EXECUTABLE = "\/usr\/bin\/hgs-settings"/)
})

test("the systemd unit can reload without restarting", () => {
  const unit = read("distro", "systemd", "hgs.service")
  assert.match(unit, /ExecReload=\/usr\/bin\/hgs reload/)
  // graphical-session.target is passive; requiring it from a service is the
  // wrong direction, and PartOf + After already express the tie.
  assert.doesNotMatch(unit, /Requires=graphical-session\.target/)
})

test("uninstall removes the directories install created", () => {
  const makefile = read("Makefile")
  for (const dir of [
    "/usr/share/hgs",
    "/usr/libexec/hgs",
    "/usr/share/doc/hgs",
  ]) {
    assert.match(
      makefile,
      new RegExp(`rmdir[^\\n]*${dir.replaceAll("/", "\\/")}`),
      `uninstall leaves ${dir} behind`,
    )
  }
})
