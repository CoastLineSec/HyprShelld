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

/** The mode of an existing file, so replacing it does not widen its access. */
function existingMode(file: Gio.File): number | null {
  try {
    const info = file.query_info(
      UNIX_MODE,
      Gio.FileQueryInfoFlags.NONE,
      null,
    )
    return info.get_attribute_uint32(UNIX_MODE)
  } catch {
    return null
  }
}

export class GioConfigFileSystem implements WritableConfigFileSystem {
  async readText(path: string): Promise<ConfigReadResult> {
    const file = Gio.File.new_for_path(path)
    if (!file.query_exists(null)) {
      return { status: "missing" }
    }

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
      return {
        status: "error",
        message: error instanceof Error ? error.message : String(error),
      }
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
    if (parent && !parent.query_exists(null)) {
      try {
        parent.make_directory_with_parents(null)
      } catch (error) {
        return {
          status: "error",
          message: `Could not create ${parent.get_path() ?? "the configuration directory"}: ${
            error instanceof Error ? error.message : String(error)
          }`,
        }
      }
    }

    const mode = existingMode(destination)
    const temporary = Gio.File.new_for_path(
      `${path}.hgs-${GLib.random_int_range(0x10000, 0xfffff).toString(16)}.tmp`,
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

      temporary.move(destination, Gio.FileCopyFlags.OVERWRITE, null, null)
      return { status: "written" }
    } catch (error) {
      try {
        temporary.delete(null)
      } catch {
        // The temporary file may never have been created.
      }
      return {
        status: "error",
        message: error instanceof Error ? error.message : String(error),
      }
    }
  }
}
