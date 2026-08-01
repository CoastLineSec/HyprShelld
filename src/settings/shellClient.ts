// Talking to the running shell.
//
// Settings is an independent application: it must work when no shell is
// running, and opening it must never start one. Both rules come from the same
// mechanism — the shell executable is a GApplication, so invoking it activates
// the running instance if there is one and STARTS a shell if there is not.
// Every command therefore asks the session bus whether the shell owns its name
// before invoking anything.

import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

const SHELL_APPLICATION_ID = "io.github.coastlinesec.hgs"
const INSTALLED_SHELL_EXECUTABLE = "/usr/bin/hgs"
const DEFAULT_TIMEOUT_MS = 2_000

export type ShellCommandOutcome =
  | Readonly<{ kind: "ok"; result: Record<string, unknown> }>
  | Readonly<{ kind: "not-running" }>
  | Readonly<{ kind: "error"; reason: string }>

/**
 * The shell binary that belongs to this build.
 *
 * A bundle run from a build directory sets `HGS_RUNTIME_DIR`, so a developer
 * build talks to its own shell rather than the installed one.
 */
export function shellExecutable(): string {
  const runtimeDir = GLib.getenv("HGS_RUNTIME_DIR")
  if (runtimeDir) {
    const sibling = GLib.build_filenamev([runtimeDir, "hgs"])
    if (GLib.file_test(sibling, GLib.FileTest.IS_EXECUTABLE)) return sibling
  }
  return INSTALLED_SHELL_EXECUTABLE
}

/** Whether a shell is running, asked of the bus rather than by trying. */
export function shellIsRunning(): boolean {
  try {
    const bus = Gio.bus_get_sync(Gio.BusType.SESSION, null)
    const reply = bus.call_sync(
      "org.freedesktop.DBus",
      "/org/freedesktop/DBus",
      "org.freedesktop.DBus",
      "NameHasOwner",
      new GLib.Variant("(s)", [SHELL_APPLICATION_ID]),
      new GLib.VariantType("(b)"),
      Gio.DBusCallFlags.NONE,
      1_000,
      null,
    )
    return reply.deepUnpack<[boolean]>()[0] === true
  } catch {
    return false
  }
}

/**
 * Runs one shell command and returns its parsed result.
 *
 * Reports `not-running` rather than starting a shell. A shell that owns its
 * name but stops answering is reported as an error once the timeout expires,
 * so a wedged shell cannot hang the window.
 */
export async function runShellCommand(
  args: readonly string[],
  timeoutMs: number = DEFAULT_TIMEOUT_MS,
): Promise<ShellCommandOutcome> {
  if (!shellIsRunning()) return { kind: "not-running" }

  return new Promise((resolve) => {
    let settled = false
    const finish = (value: ShellCommandOutcome): void => {
      if (settled) return
      settled = true
      resolve(value)
    }

    let subprocess: Gio.Subprocess
    try {
      subprocess = Gio.Subprocess.new(
        [shellExecutable(), ...args],
        Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_SILENCE,
      )
    } catch (error) {
      finish({
        kind: "error",
        reason: error instanceof Error ? error.message : String(error),
      })
      return
    }

    const timeout = GLib.timeout_add(GLib.PRIORITY_DEFAULT, timeoutMs, () => {
      subprocess.force_exit()
      finish({ kind: "error", reason: "the shell did not answer in time" })
      return GLib.SOURCE_REMOVE
    })

    subprocess.communicate_utf8_async(null, null, (source, result) => {
      GLib.source_remove(timeout)
      try {
        const [, stdout] = (source as Gio.Subprocess).communicate_utf8_finish(
          result,
        )
        const parsed = JSON.parse(stdout ?? "")
        if (parsed?.ok !== true || typeof parsed.result !== "object") {
          finish({
            kind: "error",
            reason:
              typeof parsed?.error?.message === "string"
                ? parsed.error.message
                : "the shell returned an error",
          })
          return
        }
        finish({ kind: "ok", result: parsed.result })
      } catch (error) {
        finish({
          kind: "error",
          reason: error instanceof Error ? error.message : String(error),
        })
      }
    })
  })
}
