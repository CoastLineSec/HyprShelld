export interface SurfacePresentationIdentity {
  readonly targetId: string
  readonly lifetime: number
  readonly revision: number
}

export function presentationAppliesToCurrentSurface(
  expected: SurfacePresentationIdentity,
  current: SurfacePresentationIdentity | null,
): boolean {
  return (
    current !== null &&
    current.targetId === expected.targetId &&
    current.lifetime === expected.lifetime &&
    current.revision === expected.revision
  )
}

export function attachmentHandoffTargets(
  targetId: string,
  currentlyPresented: boolean,
  successorAvailable: boolean,
): readonly string[] {
  return currentlyPresented && successorAvailable
    ? Object.freeze([targetId])
    : Object.freeze([])
}

export function generationHandoffTargets(
  transitionTargetIds: readonly string[],
  presentedTargetIds: readonly string[],
  desiredTargetIds: readonly string[],
): readonly string[] {
  if (transitionTargetIds.length === 0) return Object.freeze([])

  const desired = new Set(desiredTargetIds)
  return Object.freeze(
    [...new Set(presentedTargetIds)]
      .filter((targetId) => desired.has(targetId))
      .sort((left, right) => left.localeCompare(right)),
  )
}
