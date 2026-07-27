import type { DiagnosticService } from "../diagnostics/DiagnosticService.ts"
import { DEFAULT_CONFIG } from "./defaults.ts"
import type {
  ConfigDiagnostic,
  ConfigFileSystem,
  ConfigLoadResult,
} from "./types.ts"
import { validateConfigDocument } from "./validation.ts"

export class ConfigService {
  private result: ConfigLoadResult | null = null
  private readonly path: string
  private readonly fileSystem: ConfigFileSystem
  private readonly diagnostics: DiagnosticService

  constructor(
    path: string,
    fileSystem: ConfigFileSystem,
    diagnostics: DiagnosticService,
  ) {
    this.path = path
    this.fileSystem = fileSystem
    this.diagnostics = diagnostics
  }

  get current(): ConfigLoadResult | null {
    return this.result
  }

  async load(): Promise<ConfigLoadResult> {
    const read = await this.fileSystem.readText(this.path)
    if (read.status === "missing") {
      return this.store({
        path: this.path,
        validity: "defaults",
        effective: DEFAULT_CONFIG,
        diagnostics: [
          {
            severity: "info",
            code: "config-missing",
            path: "",
            message: "Configuration file is missing; built-in defaults are active",
          },
        ],
        rawText: null,
        parsed: null,
      })
    }
    if (read.status === "error") {
      return this.store({
        path: this.path,
        validity: "invalid",
        effective: DEFAULT_CONFIG,
        diagnostics: [
          {
            severity: "error",
            code: "config-read-failed",
            path: "",
            message: read.message,
          },
        ],
        rawText: null,
        parsed: null,
      })
    }
    if (read.content.trim() === "") {
      return this.store({
        path: this.path,
        validity: "invalid",
        effective: DEFAULT_CONFIG,
        diagnostics: [
          {
            severity: "error",
            code: "config-empty",
            path: "",
            message: "Configuration file is empty; built-in defaults are active",
          },
        ],
        rawText: read.content,
        parsed: null,
      })
    }

    let parsed: unknown
    try {
      parsed = JSON.parse(read.content)
    } catch {
      return this.store({
        path: this.path,
        validity: "invalid",
        effective: DEFAULT_CONFIG,
        diagnostics: [
          {
            severity: "error",
            code: "invalid-json",
            path: "",
            message: "Configuration is not valid JSON; built-in defaults are active",
          },
        ],
        rawText: read.content,
        parsed: null,
      })
    }

    const validation = validateConfigDocument(parsed)
    return this.store({
      path: this.path,
      validity: validation.validity,
      effective: validation.effective,
      diagnostics: validation.diagnostics,
      rawText: read.content,
      parsed: validation.parsed,
    })
  }

  private store(result: ConfigLoadResult): ConfigLoadResult {
    this.result = Object.freeze({
      ...result,
      diagnostics: Object.freeze([...result.diagnostics]),
    })
    for (const diagnostic of this.result.diagnostics) {
      this.report(diagnostic)
    }
    return this.result
  }

  private report(diagnostic: ConfigDiagnostic): void {
    const context = diagnostic.path ? { path: diagnostic.path } : {}
    if (diagnostic.severity === "error") {
      this.diagnostics.error(diagnostic.code, diagnostic.message, context)
    } else if (diagnostic.severity === "warning") {
      this.diagnostics.warning(diagnostic.code, diagnostic.message, context)
    } else {
      this.diagnostics.info(diagnostic.code, diagnostic.message, context)
    }
  }
}
