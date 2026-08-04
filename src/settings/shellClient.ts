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

const SHELL_APPLICATION_ID = "io.github.coastlinesec.hyprshelld"
const INSTALLED_SHELL_EXECUTABLE = "/usr/bin/hyprshelld"
const DEFAULT_TIMEOUT_MS = 2_000

// Commands started before the window closed must not land after it: the
// window owner arms this and cancels it on close, and every in-flight
// subprocess and bus call is tied to it.
let windowCancellable: Gio.Cancellable | null = null

export function armShellClientCancellable(): void {
  windowCancellable?.cancel()
  windowCancellable = new Gio.Cancellable()
}

export function cancelShellClient(): void {
  windowCancellable?.cancel()
  windowCancellable = null
}

export type ShellCommandOutcome =
  | Readonly<{ kind: "ok"; result: Record<string, unknown> }>
  | Readonly<{ kind: "not-running" }>
  | Readonly<{ kind: "error"; reason: string }>

/**
 * The shell binary that belongs to this build.
 *
 * A bundle run from a build directory sets `HYPRSHELLD_RUNTIME_DIR`, so a developer
 * build talks to its own shell rather than the installed one.
 */
export function shellExecutable(): string {
  const runtimeDir = GLib.getenv("HYPRSHELLD_RUNTIME_DIR")
  if (runtimeDir) {
    const sibling = GLib.build_filenamev([runtimeDir, "hyprshelld"])
    if (GLib.file_test(sibling, GLib.FileTest.IS_EXECUTABLE)) return sibling
  }
  return INSTALLED_SHELL_EXECUTABLE
}

/** Whether a shell is running, asked of the bus rather than by trying. */
export async function shellIsRunning(): Promise<boolean> {
  try {
    const bus = await new Promise<Gio.DBusConnection>((resolve, reject) => {
      Gio.bus_get(Gio.BusType.SESSION, windowCancellable, (_source, result) => {
        try {
          resolve(Gio.bus_get_finish(result))
        } catch (error) {
          reject(error instanceof Error ? error : new Error(String(error)))
        }
      })
    })
    const reply = await new Promise<GLib.Variant>((resolve, reject) => {
      bus.call(
        "org.freedesktop.DBus",
        "/org/freedesktop/DBus",
        "org.freedesktop.DBus",
        "NameHasOwner",
        new GLib.Variant("(s)", [SHELL_APPLICATION_ID]),
        new GLib.VariantType("(b)"),
        Gio.DBusCallFlags.NONE,
        1_000,
        windowCancellable,
        (_source, result) => {
          try {
            resolve(bus.call_finish(result))
          } catch (error) {
            reject(
              error instanceof Error ? error : new Error(String(error)),
            )
          }
        },
      )
    })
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
  if (!(await shellIsRunning())) return { kind: "not-running" }

  return new Promise((resolve) => {
    let settled = false
    let timeout = 0
    const finish = (value: ShellCommandOutcome): void => {
      if (settled) return
      settled = true
      if (timeout !== 0) {
        GLib.source_remove(timeout)
        timeout = 0
      }
      resolve(value)
    }

    let subprocess: Gio.Subprocess
    try {
      subprocess = Gio.Subprocess.new(
        [shellExecutable(), ...args],
        Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE,
      )
    } catch (error) {
      finish({
        kind: "error",
        reason: error instanceof Error ? error.message : String(error),
      })
      return
    }

    timeout = GLib.timeout_add(GLib.PRIORITY_DEFAULT, timeoutMs, () => {
      // The source removes itself by returning SOURCE_REMOVE; zeroing the id
      // here keeps finish() from removing a dead — possibly recycled — id.
      timeout = 0
      subprocess.force_exit()
      finish({ kind: "error", reason: "the shell did not answer in time" })
      return GLib.SOURCE_REMOVE
    })

    subprocess.communicate_utf8_async(
      null,
      windowCancellable,
      (source, result) => {
        try {
          const [, stdout, stderr] =
            (source as Gio.Subprocess).communicate_utf8_finish(result)
          const parsed = JSON.parse(stdout ?? "")
          if (parsed?.ok !== true || typeof parsed.result !== "object") {
            const shellError =
              typeof parsed?.error?.code === "string" &&
              parsed.error.code === "shell-not-running"
            if (shellError) {
              // The shell vanished between the bus check and the spawn; the
              // command answered for it instead of booting a replacement.
              finish({ kind: "not-running" })
              return
            }
            finish({
              kind: "error",
              reason:
                typeof parsed?.error?.message === "string"
                  ? parsed.error.message
                  : (stderr ?? "").trim() || "the shell returned an error",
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
      },
    )
  })
}
