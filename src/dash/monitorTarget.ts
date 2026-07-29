import type { DashPanelMonitorTarget } from "./types.ts"

export interface MonitorTargetCandidate<T> {
  readonly connector: string | null
  readonly value: T
}

export interface MonitorTargetResolution<T> {
  readonly configuredConnectors: readonly string[]
  readonly resolvedConnectors: readonly string[]
  readonly unresolvedConnectors: readonly string[]
  readonly eligible: readonly T[]
}

export function monitorTargetsEqual(
  left: DashPanelMonitorTarget,
  right: DashPanelMonitorTarget,
): boolean {
  if (left.mode !== right.mode) return false
  if (left.mode === "all" || right.mode === "all") return true
  return left.connectors.length === right.connectors.length &&
    left.connectors.every(
      (connector, index) => connector === right.connectors[index],
    )
}

export function resolveMonitorTarget<T>(
  target: DashPanelMonitorTarget,
  candidates: readonly MonitorTargetCandidate<T>[],
): MonitorTargetResolution<T> {
  const connected = new Set(
    candidates.flatMap(({ connector }) => connector ? [connector] : []),
  )

  if (target.mode === "all") {
    return Object.freeze({
      configuredConnectors: Object.freeze([]),
      resolvedConnectors: Object.freeze([...connected].sort()),
      unresolvedConnectors: Object.freeze([]),
      eligible: Object.freeze(candidates.map(({ value }) => value)),
    })
  }

  const selected = new Set(target.connectors)
  return Object.freeze({
    configuredConnectors: Object.freeze([...target.connectors]),
    resolvedConnectors: Object.freeze(
      target.connectors.filter((connector) => connected.has(connector)),
    ),
    unresolvedConnectors: Object.freeze(
      target.connectors.filter((connector) => !connected.has(connector)),
    ),
    eligible: Object.freeze(
      candidates.flatMap(({ connector, value }) =>
        connector && selected.has(connector) ? [value] : []
      ),
    ),
  })
}
