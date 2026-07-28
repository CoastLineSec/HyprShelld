import {
  cornersAreUniform,
  type BarCorners,
  type BarGeometry,
} from "../bar/geometry.ts"
import type {
  FluidGlassLayerTarget,
  FluidGlassShape,
} from "../services/fluidglass/types.ts"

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

/**
 * Selects the narrowest shape that expresses the corners.
 *
 * A uniform radius stays a `rounded-rect`. Only differing corners need the
 * compound form, and the two are not interchangeable: the compound path
 * applies an additional refraction clamp in the renderer, so using it when a
 * rounded rect would do would change how the material reads.
 */
function barGlassShape(corners: BarCorners): FluidGlassShape {
  if (cornersAreUniform(corners)) {
    return Object.freeze({
      kind: "rounded-rect" as const,
      radius: corners.topLeft,
    })
  }
  return Object.freeze({
    kind: "compound" as const,
    base: Object.freeze({
      corner_radii: Object.freeze({
        top_left: corners.topLeft,
        top_right: corners.topRight,
        bottom_right: corners.bottomRight,
        bottom_left: corners.bottomLeft,
      }),
    }),
  })
}

export function barGlassTarget(
  identity: BarTargetIdentity,
  geometry: BarGeometry,
): FluidGlassLayerTarget {
  return Object.freeze({
    id: identity.targetId,
    kind: "layer",
    selector: Object.freeze({ namespace: identity.namespace }),
    material: Object.freeze({ source: "session", name: "bar" }),
    shape: barGlassShape(geometry.corners),
    geometry: Object.freeze({
      space: "surface-local",
      x: geometry.rect.x,
      y: geometry.rect.y,
      width: geometry.rect.width,
      height: geometry.rect.height,
    }),
  })
}
