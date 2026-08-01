import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

const SHELL_APPLICATION_ID = "io.github.coastlinesec.hgs"
const INSTALLED_SHELL_EXECUTABLE = "/usr/bin/hgs"
const STATUS_TIMEOUT_MS = 2_000

export type ShellStatus =
  | { readonly kind: "running"; readonly status: Record<string, unknown> }
  | { readonly kind: "not-running" }
  | { readonly kind: "unavailable"; readonly reason: string }

function shellExecutable(): string {
  const runtimeDir = GLib.getenv("HGS_RUNTIME_DIR")
  if (runtimeDir) {
    const sibling = GLib.build_filenamev([runtimeDir, "hgs"])
    if (GLib.file_test(sibling, GLib.FileTest.IS_EXECUTABLE)) return sibling
  }
  return INSTALLED_SHELL_EXECUTABLE
}

// Whether a shell is actually running, asked of the bus rather than by trying.
//
// This check is not optional. Invoking the shell executable STARTS the shell
// when none is running, so a Settings window that simply ran `hgs status`
// would launch a desktop shell as a side effect of being opened.
function shellIsRunning(): boolean {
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

export async function readShellStatus(): Promise<ShellStatus> {
  if (!shellIsRunning()) return { kind: "not-running" }

  return new Promise((resolve) => {
    let settled = false
    const finish = (value: ShellStatus): void => {
      if (settled) return
      settled = true
      resolve(value)
    }

    let subprocess: Gio.Subprocess
    try {
      subprocess = Gio.Subprocess.new(
        [shellExecutable(), "status"],
        Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_SILENCE,
      )
    } catch (error) {
      finish({
        kind: "unavailable",
        reason: error instanceof Error ? error.message : String(error),
      })
      return
    }

    // A shell that owns its name but stops answering must not hang the window.
    const timeout = GLib.timeout_add(
      GLib.PRIORITY_DEFAULT,
      STATUS_TIMEOUT_MS,
      () => {
        subprocess.force_exit()
        finish({ kind: "unavailable", reason: "the shell did not answer in time" })
        return GLib.SOURCE_REMOVE
      },
    )

    subprocess.communicate_utf8_async(null, null, (source, result) => {
      GLib.source_remove(timeout)
      try {
        const [, stdout] = (source as Gio.Subprocess).communicate_utf8_finish(
          result,
        )
        const parsed = JSON.parse(stdout ?? "")
        if (parsed?.ok !== true || typeof parsed.result !== "object") {
          finish({ kind: "unavailable", reason: "the shell returned an error" })
          return
        }
        finish({ kind: "running", status: parsed.result })
      } catch (error) {
        finish({
          kind: "unavailable",
          reason: error instanceof Error ? error.message : String(error),
        })
      }
    })
  })
}
