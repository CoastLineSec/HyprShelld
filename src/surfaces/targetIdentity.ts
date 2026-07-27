import type { FluidGlassLayerTarget } from "../services/fluidglass/types.ts"

export interface FoundationTargetIdentity {
  readonly surfaceId: string
  readonly namespace: string
  readonly targetId: string
}

export function createFoundationTargetIdentity(
  surfaceId: string,
): FoundationTargetIdentity {
  if (!surfaceId || !/^[A-Za-z0-9._-]+$/.test(surfaceId)) {
    throw new Error(`Invalid foundation surface id: ${surfaceId}`)
  }
  return Object.freeze({
    surfaceId,
    namespace: `hgs:foundation:${surfaceId}`,
    targetId: `foundation-${surfaceId}`,
  })
}

export function foundationGlassTarget(
  identity: FoundationTargetIdentity,
  geometry: Readonly<{
    x: number
    y: number
    width: number
    height: number
  }>,
): FluidGlassLayerTarget {
  return Object.freeze({
    id: identity.targetId,
    kind: "layer",
    selector: Object.freeze({ namespace: identity.namespace }),
    material: Object.freeze({ source: "session", name: "foundation" }),
    shape: Object.freeze({ kind: "rounded-rect", radius: 18 }),
    geometry: Object.freeze({
      space: "surface-local",
      ...geometry,
    }),
  })
}
