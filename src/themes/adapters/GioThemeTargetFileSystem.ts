import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

import { GioConfigFileSystem } from "../../config/GioConfigFileSystem.ts"
import type { ThemeTargetDeleteResult, ThemeTargetFileSystem } from "./types.ts"

function isNotFound(error: unknown): boolean {
  return error instanceof GLib.Error &&
    error.matches(Gio.io_error_quark(), Gio.IOErrorEnum.NOT_FOUND)
}

export class GioThemeTargetFileSystem implements ThemeTargetFileSystem {
  private readonly files = new GioConfigFileSystem()

  readText(path: string) {
    return this.files.readText(path)
  }

  writeTextAtomically(path: string, content: string) {
    return this.files.writeTextAtomically(path, content)
  }

  async deleteFile(path: string): Promise<ThemeTargetDeleteResult> {
    const file = Gio.File.new_for_path(path)
    try {
      await new Promise<void>((resolve, reject) => {
        file.delete_async(
          GLib.PRIORITY_DEFAULT,
          null,
          (source, result) => {
            try {
              if (!source?.delete_finish(result)) {
                reject(new Error("GIO did not delete the file"))
                return
              }
              resolve()
            } catch (error) {
              reject(error)
            }
          },
        )
      })
      return { status: "deleted" }
    } catch (error) {
      if (isNotFound(error)) return { status: "missing" }
      return {
        status: "error",
        message: error instanceof Error ? error.message : String(error),
      }
    }
  }
}
