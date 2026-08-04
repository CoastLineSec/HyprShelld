import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

const INSTALLED_SETTINGS_EXECUTABLE = "/usr/bin/hyprshelld-settings"

// Resolves the Settings executable beside the running launcher first, so a
// repository build opens its own Settings rather than an installed one.
export function settingsExecutable(): string {
  const runtimeDir = GLib.getenv("HYPRSHELLD_RUNTIME_DIR")
  if (runtimeDir) {
    const sibling = GLib.build_filenamev([runtimeDir, "hyprshelld-settings"])
    if (GLib.file_test(sibling, GLib.FileTest.IS_EXECUTABLE)) return sibling
  }
  return INSTALLED_SETTINGS_EXECUTABLE
}

// Starts HyprShelld Settings, or focuses it if it is already open — GIO forwards a
// second invocation to the running instance rather than starting another.
//
// Deliberately does not go through the shell. `hyprshelld settings` is handled before
// the shell application registers its bus name, so opening Settings neither
// starts the shell nor depends on a running one. Settings has to work on a
// machine where the shell will not boot, since a bad configuration value is
// exactly the thing it exists to repair.
export function launchSettings(): { ok: boolean; error?: string } {
  try {
    Gio.Subprocess.new([settingsExecutable()], Gio.SubprocessFlags.NONE)
    return { ok: true }
  } catch (error) {
    return {
      ok: false,
      error: error instanceof Error ? error.message : String(error),
    }
  }
}
