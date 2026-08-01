// Editing the configuration source document.
//
// Every write edits the parsed source document, never the effective
// configuration. `ConfigLoadResult.effective` is lossy in both directions:
// validation drops keys it does not recognise (reporting `unknown-field`) and
// materialises every default that the file omitted. Serialising it back would
// delete hand-written keys and expand a small file into a full one. The parsed
// document on `ConfigLoadResult.parsed` is the only representation that
// survives a round trip, so it is what gets edited.
//
// Editing is copy-on-write along the addressed path only. Untouched branches
// are shared with the input document, which is therefore never mutated.

import { CURRENT_CONFIG_VERSION } from "./types.ts"

/** An address into the document, e.g. `["fluidGlass", "enabled"]`. */
export type ConfigPath = readonly string[]

/**
 * Root keys a version 1 document may contain.
 *
 * Validation warns about anything else and, while migrating, forces
 * `dashPanels` to its defaults — so a Dash Panel value written into a version 1
 * document would be inert. `upgradeRequiredFor` uses this to decide when a
 * write must also raise the document's version.
 */
const LEGACY_ROOT_KEYS: ReadonlySet<string> = new Set([
  "version",
  "diagnostics",
  "fluidGlass",
])

const LEGACY_CONFIG_VERSION = 1

export type DocumentEditFailureCode =
  | "empty-path"
  | "path-blocked"
  | "index-out-of-range"

export type DocumentEditResult =
  | Readonly<{ ok: true; document: Record<string, unknown> }>
  | Readonly<{
      ok: false
      code: DocumentEditFailureCode
      path: string
      message: string
    }>

function isPlainObject(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value)
}

function arrayIndex(segment: string): number | null {
  if (!/^\d+$/.test(segment)) return null
  return Number.parseInt(segment, 10)
}

function formatPath(path: ConfigPath): string {
  return path.join(".")
}

export function readValue(
  document: Readonly<Record<string, unknown>>,
  path: ConfigPath,
): unknown {
  let cursor: unknown = document
  for (const segment of path) {
    if (Array.isArray(cursor)) {
      const index = arrayIndex(segment)
      if (index === null) return undefined
      cursor = cursor[index]
      continue
    }
    if (!isPlainObject(cursor)) return undefined
    cursor = cursor[segment]
  }
  return cursor
}

/**
 * Whether writing to `path` also has to raise the document's version.
 *
 * Only true for a version 1 document addressed outside the keys version 1
 * understands. Writing `fluidGlass.enabled` into a version 1 file leaves the
 * version alone; writing a Dash Panel value has to raise it, because the
 * migration path replaces `dashPanels` wholesale and the written value would
 * otherwise never reach the shell.
 */
export function upgradeRequiredFor(
  document: Readonly<Record<string, unknown>>,
  path: ConfigPath,
): boolean {
  if (document.version !== LEGACY_CONFIG_VERSION) return false
  const root = path[0]
  if (root === undefined) return false
  return !LEGACY_ROOT_KEYS.has(root)
}

function assign(
  container: unknown,
  path: ConfigPath,
  depth: number,
  value: unknown,
  remove: boolean,
): DocumentEditResult {
  const segment = path[depth]
  if (segment === undefined) {
    return {
      ok: false,
      code: "empty-path",
      path: formatPath(path),
      message: "A configuration path must address at least one key",
    }
  }
  const last = depth === path.length - 1
  const here = formatPath(path.slice(0, depth + 1))

  if (Array.isArray(container)) {
    const index = arrayIndex(segment)
    // Appending at exactly the length is allowed so a first element can be
    // created; anything past that would leave holes.
    if (index === null || index > container.length) {
      return {
        ok: false,
        code: "index-out-of-range",
        path: here,
        message: `"${segment}" does not address an element of the array at "${
          formatPath(path.slice(0, depth)) || "the document root"
        }"`,
      }
    }
    const copy = [...container]
    if (last) {
      if (remove) copy.splice(index, 1)
      else copy[index] = value
      return { ok: true, document: copy as unknown as Record<string, unknown> }
    }
    const nested = assign(
      copy[index] === undefined ? {} : copy[index],
      path,
      depth + 1,
      value,
      remove,
    )
    if (!nested.ok) return nested
    copy[index] = nested.document
    return { ok: true, document: copy as unknown as Record<string, unknown> }
  }

  if (!isPlainObject(container)) {
    // Overwriting a scalar with an object would discard whatever the reader
    // put there. The document is reported as unwritable instead, which leaves
    // the file for a person to fix.
    return {
      ok: false,
      code: "path-blocked",
      path: here,
      message: `"${
        formatPath(path.slice(0, depth)) || "the document root"
      }" is not an object, so "${segment}" cannot be written`,
    }
  }

  const copy: Record<string, unknown> = { ...container }
  if (last) {
    if (remove) delete copy[segment]
    else copy[segment] = value
    return { ok: true, document: copy }
  }

  // A missing intermediate becomes an array when the next segment addresses an
  // index. Creating an object instead would produce {"0": …} where the schema
  // expects a list — which validates as the wrong shape and, for a collection
  // the validator recovers rather than rejects, silently discards the write.
  const existing = copy[segment]
  const nested = assign(
    existing === undefined
      ? arrayIndex(path[depth + 1] ?? "") === null
        ? {}
        : []
      : existing,
    path,
    depth + 1,
    value,
    remove,
  )
  if (!nested.ok) return nested
  copy[segment] = nested.document
  return { ok: true, document: copy }
}

/** Sets `path` to `value`, creating missing intermediate objects. */
export function setValue(
  document: Readonly<Record<string, unknown>>,
  path: ConfigPath,
  value: unknown,
): DocumentEditResult {
  if (path.length === 0) {
    return {
      ok: false,
      code: "empty-path",
      path: "",
      message: "A configuration path must address at least one key",
    }
  }
  return assign(document, path, 0, value, false)
}

/**
 * Removes `path`, which restores the built-in default for that key because an
 * absent key is what validation fills in from defaults.
 */
export function removeValue(
  document: Readonly<Record<string, unknown>>,
  path: ConfigPath,
): DocumentEditResult {
  if (path.length === 0) {
    return {
      ok: false,
      code: "empty-path",
      path: "",
      message: "A configuration path must address at least one key",
    }
  }
  if (readValue(document, path) === undefined) {
    return { ok: true, document: { ...document } }
  }
  return assign(document, path, 0, undefined, true)
}

/** Raises a document to the current version without touching anything else. */
export function upgradeVersion(
  document: Readonly<Record<string, unknown>>,
): Record<string, unknown> {
  return { ...document, version: CURRENT_CONFIG_VERSION }
}

/**
 * The document as it is written to disk.
 *
 * JSON carries no comments, so formatting is the only thing a round trip can
 * lose. Key order is preserved because it is the parsed object's own insertion
 * order; indentation is normalised to two spaces.
 */
export function serializeDocument(
  document: Readonly<Record<string, unknown>>,
): string {
  return `${JSON.stringify(document, null, 2)}\n`
}
