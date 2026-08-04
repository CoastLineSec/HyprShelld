import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

import type {
  ConfigReadResult,
  ConfigWriteResult,
  WritableConfigFileSystem,
} from "./types.ts"

const decoder = new TextDecoder("utf-8", { fatal: true })
const encoder = new TextEncoder()

const UNIX_MODE = "unix::mode"

/** Permission bits only; `unix::mode` also carries the file-type bits. */
const MODE_PERMISSION_MASK = 0o7777

function isNotFound(error: unknown): boolean {
  return (
    error instanceof GLib.Error &&
    error.matches(Gio.io_error_quark(), Gio.IOErrorEnum.NOT_FOUND)
  )
}

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error)
}

/** The mode of an existing file, so replacing it does not widen its access. */
async function existingMode(file: Gio.File): Promise<number | null> {
  try {
    const info = await new Promise<Gio.FileInfo>((resolve, reject) => {
      file.query_info_async(
        UNIX_MODE,
        Gio.FileQueryInfoFlags.NONE,
        GLib.PRIORITY_DEFAULT,
        null,
        (source, result) => {
          try {
            resolve(source!.query_info_finish(result))
          } catch (error) {
            reject(error)
          }
        },
      )
    })
    return info.get_attribute_uint32(UNIX_MODE) & MODE_PERMISSION_MASK
  } catch {
    return null
  }
}

export class GioConfigFileSystem implements WritableConfigFileSystem {
  async readText(path: string): Promise<ConfigReadResult> {
    // No existence pre-check: a file deleted between a check and the read
    // would surface as an error, and an errored read makes the caller reject
    // the reload instead of falling back to defaults. The read itself is the
    // authority — NOT_FOUND from it is the one true "missing".
    const file = Gio.File.new_for_path(path)
    try {
      const bytes = await new Promise<Uint8Array>((resolve, reject) => {
        file.load_contents_async(null, (source, result) => {
          try {
            const [loaded, contents] = source?.load_contents_finish(result) ?? []
            if (!loaded || !contents) {
              reject(new Error("GIO did not return configuration contents"))
              return
            }
            resolve(contents)
          } catch (error) {
            reject(error)
          }
        })
      })
      return { status: "found", content: decoder.decode(bytes) }
    } catch (error) {
      if (isNotFound(error)) {
        return { status: "missing" }
      }
      return { status: "error", message: errorMessage(error) }
    }
  }

  /**
   * Replaces the file by writing a sibling temporary file and renaming it over
   * the destination.
   *
   * The temporary file is created in the destination's own directory, so the
   * rename is within one file system and is therefore the atomic `rename(2)`
   * rather than a copy. A reader consequently observes either the previous
   * content or the new content, never a partial file. This says nothing about
   * durability: neither the data nor the directory entry is fsynced, so a power
   * loss can still lose a completed write.
   */
  async writeTextAtomically(
    path: string,
    content: string,
  ): Promise<ConfigWriteResult> {
    const destination = Gio.File.new_for_path(path)
    const parent = destination.get_parent()
    if (parent) {
      // GIO has no async recursive mkdir; this only ever runs before the
      // first write on a machine without the configuration directory, so the
      // one-time synchronous call is accepted. EXISTS is the common case and
      // not an error — checking beforehand would just reopen the race.
      try {
        parent.make_directory_with_parents(null)
      } catch (error) {
        if (
          !(error instanceof GLib.Error &&
            error.matches(Gio.io_error_quark(), Gio.IOErrorEnum.EXISTS))
        ) {
          return {
            status: "error",
            message: `Could not create ${
              parent.get_path() ?? "the configuration directory"
            }: ${errorMessage(error)}`,
          }
        }
      }
    }

    const mode = await existingMode(destination)
    // Monotonic time plus entropy: two writers racing the same destination
    // must never share a temporary file.
    const temporary = Gio.File.new_for_path(
      `${path}.hyprshelld-${GLib.get_monotonic_time().toString(16)}-${GLib.random_int_range(0x1000, 0xffff).toString(16)}.tmp`,
    )

    try {
      await new Promise<void>((resolve, reject) => {
        temporary.replace_contents_async(
          encoder.encode(content),
          null,
          false,
          Gio.FileCreateFlags.REPLACE_DESTINATION,
          null,
          (source, result) => {
            try {
              const [replaced] = source?.replace_contents_finish(result) ?? []
              if (!replaced) {
                reject(new Error("GIO did not write the configuration"))
                return
              }
              resolve()
            } catch (error) {
              reject(error)
            }
          },
        )
      })

      if (mode !== null) {
        try {
          temporary.set_attribute_uint32(
            UNIX_MODE,
            mode,
            Gio.FileQueryInfoFlags.NONE,
            null,
          )
        } catch {
          // A file system without unix modes keeps the default; the write is
          // still correct.
        }
      }

      await new Promise<void>((resolve, reject) => {
        temporary.move_async(
          destination,
          Gio.FileCopyFlags.OVERWRITE,
          GLib.PRIORITY_DEFAULT,
          null,
          null,
          (source, result) => {
            try {
              source!.move_finish(result)
              resolve()
            } catch (error) {
              reject(error)
            }
          },
        )
      })
      return { status: "written" }
    } catch (error) {
      try {
        temporary.delete(null)
      } catch {
        // The temporary file may never have been created.
      }
      return { status: "error", message: errorMessage(error) }
    }
  }
}
