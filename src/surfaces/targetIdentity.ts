import {
  cornersAreUniform,
  type BarCorners,
  type BarGeometry,
} from "../bar/geometry.ts"
import type {
  FluidGlassLayerTarget,
  FluidGlassShape,
} from "../services/fluidglass/types.ts"
import {
  createDashPanelInstanceIdentity,
} from "../dash/identity.ts"
import type {
  DashPanelId,
  DashPanelInstanceIdentity,
} from "../dash/types.ts"

export type DashPanelTargetIdentity = DashPanelInstanceIdentity

export function createDashPanelTargetIdentity(
  panelId: DashPanelId,
  outputId: string,
): DashPanelTargetIdentity {
  return createDashPanelInstanceIdentity(panelId, outputId)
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

/**
 * The glass target for a panel instance.
 *
 * Geometry is deliberately absent. The compositor already knows where the
 * surface is, every frame and mid-animation, and the panel's own input region
 * already describes which part of that surface is visible — it has to, or
 * clicks would land on the empty space beside the panel. Publishing geometry as
 * well would give two processes their own idea of one rectangle, and every
 * expensive bug in this shell has come from those two ideas disagreeing.
 *
 * Shape still crosses, because a layer surface carries no corner radius the
 * compositor could read.
 */
export function barGlassTarget(
  identity: DashPanelTargetIdentity,
  geometry: BarGeometry,
): FluidGlassLayerTarget {
  return Object.freeze({
    id: identity.targetId,
    kind: "layer",
    selector: Object.freeze({ namespace: identity.namespace }),
    material: Object.freeze({ source: "session", name: "bar" }),
    shape: barGlassShape(geometry.corners),
  })
}
