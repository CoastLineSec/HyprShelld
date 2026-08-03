// The configuration Settings reads and writes.
//
// Settings owns no configuration of its own. It reads the same file the shell
// reads, validates with the same validator, and asks the running shell to
// reload afterwards. There is one configuration authority and Settings is a
// client of it.

import { ConfigService } from "../config/ConfigService.ts"
import { ConfigWriter, type ConfigEdit } from "../config/ConfigWriter.ts"
import { readValue, type ConfigPath } from "../config/document.ts"
import type { ConfigLoadResult, WritableConfigFileSystem } from "../config/types.ts"
import type { DiagnosticService } from "../diagnostics/DiagnosticService.ts"

/**
 * What became of the reload request that follows a write.
 *
 * `requested` is deliberately not `applied`: the shell answers the reload
 * command before it re-reads the file, so a successful request proves the shell
 * accepted the command, not that the new values are live. The Overview page
 * reports the validity the shell actually ended up with.
 */
export type ReloadOutcome =
  | Readonly<{ kind: "requested" }>
  /** Nothing changed on disk, so no reload was asked for. */
  | Readonly<{ kind: "unnecessary" }>
  | Readonly<{ kind: "shell-not-running" }>
  | Readonly<{ kind: "failed"; reason: string }>

export type SettingChangeOutcome =
  | Readonly<{
      kind: "saved"
      changed: boolean
      versionUpgraded: boolean
      reload: ReloadOutcome
    }>
  /** The value would stop the shell loading its configuration. */
  | Readonly<{ kind: "rejected"; messages: readonly string[] }>
  /** The file changed underneath Settings; the caller should reload and retry. */
  | Readonly<{ kind: "stale" }>
  | Readonly<{ kind: "failed"; message: string }>

export interface ConfigurationStoreOptions {
  readonly path: string
  readonly fileSystem: WritableConfigFileSystem
  readonly diagnostics: DiagnosticService
  readonly requestReload: () => Promise<ReloadOutcome>
}

export class ConfigurationStore {
  private readonly service: ConfigService
  private readonly writer: ConfigWriter
  private readonly requestReload: () => Promise<ReloadOutcome>
  private result: ConfigLoadResult | null = null

  constructor(options: ConfigurationStoreOptions) {
    this.service = new ConfigService(
      options.path,
      options.fileSystem,
      options.diagnostics,
    )
    this.writer = new ConfigWriter(options.path, options.fileSystem)
    this.requestReload = options.requestReload
  }

  get current(): ConfigLoadResult | null {
    return this.result
  }

  async load(): Promise<ConfigLoadResult> {
    this.result = await this.service.load()
    return this.result
  }

  /**
   * The value a control should display.
   *
   * Read from the effective configuration, not the source document, so a
   * control shows the value the shell is actually running on including every
   * default the file omits.
   */
  effectiveValue(path: ConfigPath): unknown {
    const effective = this.result?.effective
    if (!effective) return undefined
    return readValue(effective as unknown as Record<string, unknown>, path)
  }

  /** Whether the file states this value itself rather than inheriting it. */
  isStated(path: ConfigPath): boolean {
    const parsed = this.result?.parsed
    if (!parsed) return false
    return readValue(parsed, path) !== undefined
  }

  async change(edits: readonly ConfigEdit[]): Promise<SettingChangeOutcome> {
    // A store that never loaded has no base expectation at all. Passing null
    // would claim "I expect no file", and the first write against an existing
    // file would be refused as stale forever.
    if (!this.result) await this.load()
    const outcome = await this.writer.write({
      edits,
      baseText: this.result?.rawText ?? null,
    })

    if (outcome.status === "stale") {
      // The file changed underneath Settings. Reload before reporting, so
      // the retry banner quotes what the file actually says now.
      await this.load()
      return { kind: "stale" }
    }
    if (outcome.status === "failed") {
      return { kind: "failed", message: outcome.message }
    }
    if (outcome.status === "unwritable") {
      return { kind: "failed", message: outcome.message }
    }
    if (outcome.status === "rejected") {
      return {
        kind: "rejected",
        messages: outcome.diagnostics
          .filter(({ severity }) => severity === "error")
          .map(({ path, message }) => (path ? `${path}: ${message}` : message)),
      }
    }

    await this.load()
    if (!outcome.changed) {
      return {
        kind: "saved",
        changed: false,
        versionUpgraded: false,
        reload: { kind: "unnecessary" },
      }
    }

    return {
      kind: "saved",
      changed: true,
      versionUpgraded: outcome.versionUpgraded,
      reload: await this.requestReload(),
    }
  }
}
