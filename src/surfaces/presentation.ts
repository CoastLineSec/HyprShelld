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
