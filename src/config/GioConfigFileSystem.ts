import Gio from "gi://Gio?version=2.0"

import type {
  ConfigFileSystem,
  ConfigReadResult,
} from "./types.ts"

const decoder = new TextDecoder("utf-8", { fatal: true })

export class GioConfigFileSystem implements ConfigFileSystem {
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
}
