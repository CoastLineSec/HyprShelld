// The configuration Settings reads and writes.
//
// Settings owns no configuration of its own. It reads the same file the shell
// reads, validates with the same validator, and asks the running shell to
// reload afterwards. There is one configuration authority and Settings is a
// client of it.

import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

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
  /** Called after every successful load with the fresh result. */
  readonly loaded?: (result: ConfigLoadResult) => void
}

export class ConfigurationStore {
  private readonly service: ConfigService
  private readonly writer: ConfigWriter
  private readonly requestReload: () => Promise<ReloadOutcome>
  private readonly loaded?: (result: ConfigLoadResult) => void
  private result: ConfigLoadResult | null = null
  private readonly path: string
  private readonly externalListeners = new Set<() => void>()
  private monitor: Gio.FileMonitor | null = null
  private monitorDebounce = 0
  private writing = false

  constructor(options: ConfigurationStoreOptions) {
    this.service = new ConfigService(
      options.path,
      options.fileSystem,
      options.diagnostics,
    )
    this.writer = new ConfigWriter(options.path, options.fileSystem)
    this.requestReload = options.requestReload
    this.loaded = options.loaded
    this.path = options.path
  }

  /**
   * Reports edits made outside Settings — an editor, the shell, a sync tool.
   *
   * The first subscription arms a file monitor; a change reloads the store
   * and then tells every listener, so open pages can bring their controls
   * back in line with the file. Settings' own writes reload synchronously in
   * change(), so the monitor stays quiet for them.
   */
  subscribeExternalChanges(listener: () => void): () => void {
    this.externalListeners.add(listener)
    this.armMonitor()
    return () => this.externalListeners.delete(listener)
  }

  private armMonitor(): void {
    if (this.monitor) return
    try {
      this.monitor = Gio.File.new_for_path(this.path).monitor_file(
        Gio.FileMonitorFlags.NONE,
        null,
      )
    } catch {
      // A path that cannot be watched degrades to write-time refreshes.
      return
    }
    this.monitor.connect("changed", () => {
      if (this.writing) return
      if (this.monitorDebounce !== 0) GLib.source_remove(this.monitorDebounce)
      this.monitorDebounce = GLib.timeout_add(
        GLib.PRIORITY_DEFAULT,
        250,
        () => {
          this.monitorDebounce = 0
          void this.load().then(() => {
            for (const listener of this.externalListeners) listener()
          }).catch(() => undefined)
          return GLib.SOURCE_REMOVE
        },
      )
    })
  }

  get current(): ConfigLoadResult | null {
    return this.result
  }

  async load(): Promise<ConfigLoadResult> {
    this.result = await this.service.load()
    this.loaded?.(this.result)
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
    this.writing = true
    let outcome
    try {
      outcome = await this.writer.write({
        edits,
        baseText: this.result?.rawText ?? null,
      })
    } finally {
      // The trailing monitor event for our own write may still be queued;
      // the debounce window covers it, and change() reloads regardless.
      GLib.timeout_add(GLib.PRIORITY_DEFAULT, 400, () => {
        this.writing = false
        return GLib.SOURCE_REMOVE
      })
    }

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
