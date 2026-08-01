// Writing the configuration file.
//
// Every write re-reads the file, edits the parsed source document, validates
// the edited document with the shell's own validator, and replaces the file
// atomically. Five properties matter and each one is load-bearing:
//
//   * Unknown keys survive. The edit is applied to the parsed document, so a
//     key the shell does not recognise is written back exactly as it was found.
//   * A document the shell would reject is never written. Validation runs
//     first, using `validateConfigDocument` rather than a second contract, so
//     Settings cannot write a value that stops the shell reloading.
//   * A file edited elsewhere is not clobbered. The caller passes the text its
//     edit was based on; if the file no longer matches, the write is refused.
//   * Writes do not interleave. Each write runs after the previous one has
//     finished, so two controls changed in quick succession compose instead of
//     racing.
//   * A file that cannot be parsed is left alone. Overwriting it would discard
//     content a person may be part-way through editing by hand.

import {
  serializeDocument,
  setValue,
  removeValue,
  upgradeRequiredFor,
  upgradeVersion,
  type ConfigPath,
} from "./document.ts"
import { CURRENT_CONFIG_VERSION } from "./types.ts"
import type {
  ConfigDiagnostic,
  ConfigValidity,
  WritableConfigFileSystem,
} from "./types.ts"
import { validateConfigDocument } from "./validation.ts"

/**
 * One change. An absent `value` removes the key, which restores its built-in
 * default because validation fills an absent key from defaults.
 */
export interface ConfigEdit {
  readonly path: ConfigPath
  readonly value?: unknown
}

export type ConfigWriteOutcome =
  /** The file now contains the edit, or already did. */
  | Readonly<{
      status: "written"
      changed: boolean
      validity: ConfigValidity
      versionUpgraded: boolean
      diagnostics: readonly ConfigDiagnostic[]
      text: string
    }>
  /** The edited document would stop the shell loading. Nothing was written. */
  | Readonly<{
      status: "rejected"
      validity: ConfigValidity
      diagnostics: readonly ConfigDiagnostic[]
    }>
  /** The file changed since it was read. Nothing was written. */
  | Readonly<{ status: "stale" }>
  /** The file cannot be edited safely. Nothing was written. */
  | Readonly<{ status: "unwritable"; code: string; message: string }>
  /** Reading or replacing the file failed. */
  | Readonly<{ status: "failed"; message: string }>

export interface ConfigWriteRequest {
  readonly edits: readonly ConfigEdit[]
  /**
   * The file text the edit was based on, from `ConfigLoadResult.rawText`. Null
   * asserts the file did not exist. Undefined skips the check, which is only
   * correct for a caller that has no prior read to compare against.
   */
  readonly baseText?: string | null
}

/** A document for a configuration file that does not exist yet. */
function emptyDocument(): Record<string, unknown> {
  return { version: CURRENT_CONFIG_VERSION }
}

export class ConfigWriter {
  private readonly path: string
  private readonly fileSystem: WritableConfigFileSystem
  private queue: Promise<unknown> = Promise.resolve()

  constructor(path: string, fileSystem: WritableConfigFileSystem) {
    this.path = path
    this.fileSystem = fileSystem
  }

  get filePath(): string {
    return this.path
  }

  /** Applies `edits` as one write. Writes are serialised in call order. */
  write(request: ConfigWriteRequest): Promise<ConfigWriteOutcome> {
    const run = this.queue.then(
      () => this.perform(request),
      () => this.perform(request),
    )
    // The queue tracks completion only; a rejection here must not poison the
    // writes behind it.
    this.queue = run.catch(() => undefined)
    return run
  }

  private async perform(
    request: ConfigWriteRequest,
  ): Promise<ConfigWriteOutcome> {
    const read = await this.fileSystem.readText(this.path)
    if (read.status === "error") {
      return { status: "failed", message: read.message }
    }

    const onDisk = read.status === "found" ? read.content : null
    if (request.baseText !== undefined && request.baseText !== onDisk) {
      return { status: "stale" }
    }

    let document: Record<string, unknown>
    if (onDisk === null) {
      document = emptyDocument()
    } else if (onDisk.trim() === "") {
      document = emptyDocument()
    } else {
      let parsed: unknown
      try {
        parsed = JSON.parse(onDisk)
      } catch {
        return {
          status: "unwritable",
          code: "invalid-json",
          message:
            "The configuration file is not valid JSON. Fix or reset it before changing settings.",
        }
      }
      if (
        typeof parsed !== "object" ||
        parsed === null ||
        Array.isArray(parsed)
      ) {
        return {
          status: "unwritable",
          code: "wrong-root-type",
          message:
            "The configuration file's root is not a JSON object. Fix or reset it before changing settings.",
        }
      }
      document = parsed as Record<string, unknown>
    }

    let versionUpgraded = false
    for (const edit of request.edits) {
      if (upgradeRequiredFor(document, edit.path)) {
        document = upgradeVersion(document)
        versionUpgraded = true
      }
      const applied =
        "value" in edit
          ? setValue(document, edit.path, edit.value)
          : removeValue(document, edit.path)
      if (!applied.ok) {
        return {
          status: "unwritable",
          code: applied.code,
          message: applied.message,
        }
      }
      document = applied.document
    }

    const validation = validateConfigDocument(document)
    if (
      validation.validity === "invalid" ||
      validation.validity === "unsupported"
    ) {
      return {
        status: "rejected",
        validity: validation.validity,
        diagnostics: validation.diagnostics,
      }
    }

    const text = serializeDocument(document)
    if (text === onDisk) {
      return {
        status: "written",
        changed: false,
        validity: validation.validity,
        versionUpgraded,
        diagnostics: validation.diagnostics,
        text,
      }
    }

    const written = await this.fileSystem.writeTextAtomically(this.path, text)
    if (written.status === "error") {
      return { status: "failed", message: written.message }
    }

    return {
      status: "written",
      changed: true,
      validity: validation.validity,
      versionUpgraded,
      diagnostics: validation.diagnostics,
      text,
    }
  }
}
