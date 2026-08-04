// Identity for a shell surface instance.
//
// A shell surface is one of a small, closed set of kinds — the Dash Panel, the
// Dock, the Frame. Each is configured as one definition and realised as one
// instance per targeted monitor, and every name a running instance is known by
// derives from the same tuple: its kind, its definition's id, and its output.
//
// The names are a contract, not an implementation detail. `namespace` is what
// the compositor matches layer rules against and what Fluid Glass selects on;
// `targetId` is what the plugin reports readiness for. Changing either would
// break rules a person has written and would silently stop glass resolving, so
// the format is fixed and tested.

/** The shell surfaces HyprShelld draws. Not extensible by enhancements. */
export type ShellSurfaceKind = "dash" | "dock" | "frame"

export const SHELL_SURFACE_KINDS: readonly ShellSurfaceKind[] = Object.freeze([
  "dash",
  "dock",
  "frame",
])

export interface ShellSurfaceInstanceIdentity {
  readonly kind: ShellSurfaceKind
  /** The configured definition's stable id, such as `dash1` or `dock1`. */
  readonly definitionId: string
  readonly outputId: string
  readonly instanceId: string
  readonly surfaceId: string
  readonly namespace: string
  readonly targetId: string
}

const OUTPUT_ID = /^[A-Za-z0-9._-]+$/

/**
 * Ids are the kind followed by a one-based ordinal: `dash1`, `dock2`.
 *
 * The ordinal never restarts and is never reused, so an id identifies the same
 * configured surface for the life of a configuration file.
 */
export function shellSurfaceIdPattern(kind: ShellSurfaceKind): RegExp {
  return new RegExp(`^${kind}[1-9][0-9]*$`)
}

export function isShellSurfaceId(
  kind: ShellSurfaceKind,
  value: unknown,
): value is string {
  return typeof value === "string" && shellSurfaceIdPattern(kind).test(value)
}

export function createShellSurfaceInstanceIdentity(
  kind: ShellSurfaceKind,
  definitionId: string,
  outputId: string,
): ShellSurfaceInstanceIdentity {
  if (!isShellSurfaceId(kind, definitionId)) {
    throw new Error(`Invalid ${kind} surface id: ${definitionId}`)
  }
  if (!outputId || !OUTPUT_ID.test(outputId)) {
    throw new Error(`Invalid ${kind} surface output id: ${outputId}`)
  }

  return Object.freeze({
    kind,
    definitionId,
    outputId,
    instanceId: `${definitionId}@${outputId}`,
    surfaceId: `${definitionId}-${outputId}`,
    namespace: `hyprshelld:${kind}:${definitionId}:${outputId}`,
    targetId: `${kind}-${definitionId}-${outputId}`,
  })
}
