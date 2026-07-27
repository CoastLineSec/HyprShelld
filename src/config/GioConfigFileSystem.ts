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
      const [bytes] = await file.load_contents_async(null)
      return { status: "found", content: decoder.decode(bytes) }
    } catch (error) {
      return {
        status: "error",
        message: error instanceof Error ? error.message : String(error),
      }
    }
  }
}
