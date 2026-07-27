import type { FluidGlassLayerTarget } from "../services/fluidglass/types.ts"

export interface BarTargetIdentity {
  readonly surfaceId: string
  readonly namespace: string
  readonly targetId: string
}

export function createBarTargetIdentity(
  surfaceId: string,
): BarTargetIdentity {
  if (!surfaceId || !/^[A-Za-z0-9._-]+$/.test(surfaceId)) {
    throw new Error(`Invalid bar surface id: ${surfaceId}`)
  }
  return Object.freeze({
    surfaceId,
    namespace: `hgs:bar:${surfaceId}`,
    targetId: `bar-${surfaceId}`,
  })
}

export function barGlassTarget(
  identity: BarTargetIdentity,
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
    material: Object.freeze({ source: "session", name: "bar" }),
    shape: Object.freeze({ kind: "rounded-rect", radius: 18 }),
    geometry: Object.freeze({
      space: "surface-local",
      ...geometry,
    }),
  })
}
