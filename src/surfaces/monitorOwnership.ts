export interface MonitorOwnershipChanges<T> {
  readonly added: readonly T[]
  readonly retained: readonly T[]
  readonly removed: readonly T[]
}

export function reconcileMonitorOwnership<T>(
  existing: ReadonlySet<T>,
  current: readonly T[],
): MonitorOwnershipChanges<T> {
  const currentSet = new Set(current)
  const uniqueCurrent = [...currentSet]
  return Object.freeze({
    added: Object.freeze(
      uniqueCurrent.filter((monitor) => !existing.has(monitor)),
    ),
    retained: Object.freeze(
      uniqueCurrent.filter((monitor) => existing.has(monitor)),
    ),
    removed: Object.freeze(
      [...existing].filter((monitor) => !currentSet.has(monitor)),
    ),
  })
}
